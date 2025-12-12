import { useEffect, useState, useCallback, useRef } from 'react';

export const useRosConnection = () => {
  const [connected, setConnected] = useState(false);
  const [drawerData, setDrawerData] = useState({});
  const [robotData, setRobotData] = useState({
    status: 'idle',
    battery: 100,
    currentTask: 'None',
    lastRunTime: null,
  });
  const [ws, setWs] = useState(null);
  const reconnectTimeoutRef = useRef(null);
  const reconnectAttemptsRef = useRef(0);
  const maxReconnectAttempts = 10;

  const log = useCallback((message, data = null) => {
    const timestamp = new Date().toLocaleTimeString();
    if (data) {
      console.log(`[${timestamp}] 🤖 ROS:`, message, data);
    } else {
      console.log(`[${timestamp}] 🤖 ROS:`, message);
    }
  }, []);

  const connect = useCallback(() => {
    if (reconnectTimeoutRef.current) {
      clearTimeout(reconnectTimeoutRef.current);
      reconnectTimeoutRef.current = null;
    }

    const wsUrl = import.meta.env.VITE_WS_URL || 'ws://localhost:3001';
    const fullUrl = `${wsUrl}/api/ros/stream`;
    
    log(`Connecting to backend ROS proxy at ${fullUrl}...`);
    log(`Attempt ${reconnectAttemptsRef.current + 1}/${maxReconnectAttempts}`);

    try {
      const websocket = new WebSocket(fullUrl);

      websocket.onopen = () => {
        log('✅ Connected to backend ROS proxy');
        setConnected(true);
        reconnectAttemptsRef.current = 0;

        // Subscribe to drawer status
        websocket.send(JSON.stringify({
          op: 'subscribe',
          topic: '/drawer_status',
          type: 'move_program_interfaces/msg/DrawerArrayStatus'
        }));

        // Subscribe to placement events
        websocket.send(JSON.stringify({
          op: 'subscribe',
          topic: '/placement_event',
          type: 'move_program_interfaces/msg/PlacementEvent'
        }));

        log('📡 Subscribed to ROS topics');
      };

      websocket.onmessage = (event) => {
        try {
          const data = JSON.parse(event.data);
          
          if (data.op === 'status') {
            log(`Status: ${data.msg}`, data);
            return;
          }
          
          if (data.topic === '/drawer_status' && data.msg) {
            const newDrawerData = {};
            
            data.msg.drawers.forEach(drawer => {
              let uiStatus = 'nothing';
              
              if (drawer.status === 'full') {
                uiStatus = 'full';
              } else if (drawer.status === 'near_full') {
                uiStatus = 'miss';
              } else if (drawer.status === 'ok') {
                uiStatus = drawer.item_count > 0 ? 'ok' : 'nothing';
              }
              
              newDrawerData[drawer.drawer_id] = {
                status: uiStatus,
                itemCount: drawer.item_count,
                capacity: drawer.capacity,
                fullnessPercent: drawer.fullness_percent,
                objectType: drawer.object_type,
                rawStatus: drawer.status // Keep original status for reference
              };
            });
            
            setDrawerData(newDrawerData);
            log(`📦 Updated ${Object.keys(newDrawerData).length} drawers`);
          }

          if (data.topic === '/placement_event' && data.msg) {
            if (data.msg.success) {
              log(`✅ Item placed: ${data.msg.object_type} → drawer ${data.msg.drawer_id}`);
            } else {
              log(`❌ Placement failed: ${data.msg.failure_reason}`);
            }
          }
        } catch (error) {
          console.error('Error parsing message:', error);
        }
      };

      websocket.onerror = (error) => {
        console.error('❌ WebSocket error:', error);
        setConnected(false);
      };

      websocket.onclose = (event) => {
        log(`❌ Disconnected from backend (code: ${event.code}, reason: ${event.reason})`);
        setConnected(false);
        setWs(null);
        
        if (reconnectAttemptsRef.current < maxReconnectAttempts) {
          const delay = Math.min(1000 * Math.pow(2, reconnectAttemptsRef.current), 30000);
          log(`🔄 Reconnecting in ${delay/1000}s...`);
          
          reconnectTimeoutRef.current = setTimeout(() => {
            reconnectAttemptsRef.current++;
            connect();
          }, delay);
        } else {
          log('❌ Max reconnection attempts reached. Please refresh the page.');
        }
      };

      setWs(websocket);
    } catch (error) {
      console.error('Failed to create WebSocket:', error);
      setConnected(false);
    }
  }, [log]);

  useEffect(() => {
    connect();

    return () => {
      if (reconnectTimeoutRef.current) {
        clearTimeout(reconnectTimeoutRef.current);
      }
      if (ws) {
        ws.close();
      }
    };
  }, [connect]);

  const startRobot = useCallback(() => {
    if (!ws || !connected) {
      log('❌ Cannot start robot - not connected');
      return false;
    }
    log('🚀 Starting robot...');
    // TODO: Publish to /robot_control topic
    return true;
  }, [ws, connected, log]);

  const pauseRobot = useCallback(() => {
    if (!ws || !connected) {
      log('❌ Cannot pause robot - not connected');
      return false;
    }
    log('⏸️ Pausing robot...');
    return true;
  }, [ws, connected, log]);

  const stopRobot = useCallback(() => {
    if (!ws || !connected) {
      log('❌ Cannot stop robot - not connected');
      return false;
    }
    log('⏹️ Stopping robot...');
    return true;
  }, [ws, connected, log]);

  const resumeRobot = useCallback(() => {
    if (!ws || !connected) {
      log('❌ Cannot resume robot - not connected');
      return false;
    }
    log('▶️ Resuming robot...');
    return true;
  }, [ws, connected, log]);

  return {
    connected,
    drawerData,
    robotData,
    startRobot,
    pauseRobot,
    stopRobot,
    resumeRobot,
  };
};