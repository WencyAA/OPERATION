import express from 'express';
import expressWs from 'express-ws';
import { WebSocket } from 'ws';

const router = express.Router();
const wsInstance = expressWs(router);

// ROS Bridge connection
let rosBridgeWs = null;
let rosBridgeConnected = false;
let isConnecting = false;

// Connect to ROS Bridge with timeout
function connectToROSBridge() {
  if (isConnecting) return;
  isConnecting = true;

  const ROS_BRIDGE_URL = process.env.ROS_BRIDGE_URL || 'ws://localhost:9090';
  
  console.log(`🔌 Connecting to ROS Bridge at ${ROS_BRIDGE_URL}...`);
  
  try {
    rosBridgeWs = new WebSocket(ROS_BRIDGE_URL, {
      handshakeTimeout: 5000 // 5 second timeout
    });
    
    rosBridgeWs.on('open', () => {
      console.log('✅ Connected to ROS Bridge');
      rosBridgeConnected = true;
      isConnecting = false;
    });
    
    rosBridgeWs.on('close', () => {
      console.log('❌ ROS Bridge disconnected, will retry in 5s');
      rosBridgeConnected = false;
      isConnecting = false;
      rosBridgeWs = null;
      setTimeout(connectToROSBridge, 5000);
    });
    
    rosBridgeWs.on('error', (error) => {
      console.error('❌ ROS Bridge error:', error.message);
      rosBridgeConnected = false;
      isConnecting = false;
      rosBridgeWs = null;
      setTimeout(connectToROSBridge, 5000);
    });
  } catch (error) {
    console.error('❌ Failed to create WebSocket:', error.message);
    isConnecting = false;
    setTimeout(connectToROSBridge, 5000);
  }
}

// Initialize connection (non-blocking)
setTimeout(connectToROSBridge, 1000);

// REST: Check connection status
router.get('/status', (req, res) => {
  res.json({ 
    connected: rosBridgeConnected,
    url: process.env.ROS_BRIDGE_URL || 'ws://localhost:9091',
    isConnecting: isConnecting
  });
});

// WebSocket: Stream ROS data
router.ws('/stream', (ws, req) => {
  console.log('✅ Client connected to ROS stream');
  
  let messageHandler = null;
  
  const setupForwarding = () => {
    if (!rosBridgeWs || !rosBridgeConnected) {
      ws.send(JSON.stringify({
        op: 'status',
        level: 'warning',
        msg: 'ROS Bridge not connected yet'
      }));
      return;
    }
    
    // Forward ROS → Client
    messageHandler = (data) => {
      if (ws.readyState === WebSocket.OPEN) {
        try {
          ws.send(data.toString());
        } catch (error) {
          console.error('Error sending to client:', error.message);
        }
      }
    };
    
    rosBridgeWs.on('message', messageHandler);
  };
  
  // Setup forwarding immediately or wait for connection
  if (rosBridgeConnected) {
    setupForwarding();
  } else {
    const checkInterval = setInterval(() => {
      if (rosBridgeConnected) {
        clearInterval(checkInterval);
        setupForwarding();
      }
    }, 500);
    
    // Stop checking after 30 seconds
    setTimeout(() => clearInterval(checkInterval), 30000);
  }
  
  // Forward Client → ROS
  ws.on('message', (data) => {
    try {
      const msg = JSON.parse(data);
      
      // Whitelist safe operations
      const allowedOps = ['subscribe', 'unsubscribe', 'advertise', 'unadvertise'];
      if (!allowedOps.includes(msg.op)) {
        console.warn(`⚠️  Blocked operation: ${msg.op}`);
        return;
      }
      
      if (rosBridgeConnected && rosBridgeWs) {
        rosBridgeWs.send(data);
        console.log(`📤 Forwarded ${msg.op} to ROS: ${msg.topic || 'unknown'}`);
      } else {
        ws.send(JSON.stringify({
          op: 'status',
          level: 'error',
          msg: 'ROS Bridge not connected'
        }));
      }
    } catch (error) {
      console.error('❌ Invalid message from client:', error.message);
    }
  });
  
  ws.on('close', () => {
    console.log('❌ Client disconnected from ROS stream');
    if (rosBridgeWs && messageHandler) {
      rosBridgeWs.off('message', messageHandler);
    }
  });
  
  ws.on('error', (error) => {
    console.error('❌ Client WebSocket error:', error.message);
  });
});

export default router;