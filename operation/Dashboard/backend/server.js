import express from 'express';
import cors from 'cors';
import helmet from 'helmet';
import dotenv from 'dotenv';
import { WebSocketServer } from 'ws';
import { createServer } from 'http';
import rateLimit from 'express-rate-limit';
import { fileURLToPath } from 'url';
import { dirname, join } from 'path';
import expressWs from 'express-ws';

dotenv.config();

// Import routes
import rosProxyRoutes from './routes/ros-proxy.js';
import errorReportRoutes from './routes/errorReports.js';
import chatRoutes from './routes/chat.js';
import dashboardRoutes from './routes/dashboard.js';
import slackEventsRoutes from './routes/slack-events.js';
import authRoutes from './routes/auth.js';           // ✅ NEW
import companiesRoutes from './routes/companies.js'; // ✅ NEW
import usersRoutes from './routes/users.js';         // ✅ NEW
import { initDatabase } from './database/init.js';

const __filename = fileURLToPath(import.meta.url);
const __dirname = dirname(__filename);

const app = express();
const PORT = process.env.PORT || 3001;
expressWs(app); 

// Trust proxy
app.set('trust proxy', 1);

// Create HTTP server
const server = createServer(app);

// WebSocket server on /ws path
const wss = new WebSocketServer({ 
  server,
  path: '/ws'
});

// ============================================
// Rate Limiting
// ============================================

// General API rate limiter
const apiLimiter = rateLimit({
  windowMs: parseInt(process.env.RATE_LIMIT_WINDOW_MS) || 15 * 60 * 1000,
  max: parseInt(process.env.RATE_LIMIT_MAX_REQUESTS) || 100,
  message: 'Too many requests from this IP, please try again later.',
  standardHeaders: true,
  legacyHeaders: false,
  skip: (req) => req.path === '/api/health'
});

// ✅ NEW: Strict rate limiter for authentication endpoints
const authLimiter = rateLimit({
  windowMs: 15 * 60 * 1000, // 15 minutes
  max: 5, // 5 attempts
  skipSuccessfulRequests: true, // Don't count successful requests
  standardHeaders: true,
  legacyHeaders: false,
  handler: (req, res) => {
    res.status(429).json({
      success: false,
      error: 'Too many authentication attempts. Please try again in 15 minutes.'
    });
  }
});

// ============================================
// CORS Configuration
// ============================================
app.use(cors({
  origin: function(origin, callback) {
    const allowedOrigins = [
      'https://operators.intuitivemotion.ai',
      'http://localhost:5173',
      'http://localhost:3000'
    ];
    if (!origin) return callback(null, true);
    if (allowedOrigins.indexOf(origin) !== -1) {
      callback(null, true);
    } else {
      callback(null, true); // Allow all origins in development
    }
  },
  credentials: true,
  methods: ['GET', 'POST', 'PUT', 'DELETE', 'OPTIONS', 'PATCH'],
  allowedHeaders: ['Content-Type', 'Authorization', 'X-Requested-With'],
  exposedHeaders: ['Content-Length', 'Content-Type']
}));

// ============================================
// Security Middleware
// ============================================
app.use(helmet({
  crossOriginResourcePolicy: { policy: "cross-origin" },
  contentSecurityPolicy: false
}));

// ============================================
// Body Parsing
// ============================================
app.use(express.json({ 
  limit: '10mb',
  verify: (req, res, buf) => {
    if (req.originalUrl.includes('/api/slack/events')) {
      req.rawBody = buf.toString('utf8');
    }
  }
}));
app.use(express.urlencoded({ extended: true, limit: '10mb' }));

// ============================================
// Apply Rate Limiting
// ============================================
app.use('/api/', apiLimiter);
// Auth routes get stricter rate limiting (applied in auth.js)

// ============================================
// Static Files
// ============================================
app.use('/uploads', express.static(join(__dirname, 'uploads')));

// ============================================
// WebSocket Handling
// ============================================
const connectedClients = new Map();

wss.on('connection', (ws, req) => {
  const clientId = Math.random().toString(36).substr(2, 9);
  const clientIp = req.headers['x-forwarded-for']?.split(',')[0] || req.socket.remoteAddress;
  
  connectedClients.set(clientId, { ws, location: null, userClientId: null });
  
  console.log(`✅ WebSocket Client ${clientId} connected from ${clientIp}`);
  console.log(`📊 Total clients: ${connectedClients.size}`);
  
  ws.send(JSON.stringify({
    type: 'connection',
    message: 'Connected to server',
    serverClientId: clientId,
    timestamp: new Date().toISOString()
  }));
  
  ws.isAlive = true;
  
  ws.on('pong', () => {
    ws.isAlive = true;
  });
  
  ws.on('message', (message) => {
    try {
      const data = JSON.parse(message);
      console.log(`📨 WebSocket message from ${clientId}:`, data);
      
      if (data.location && data.clientId) {
        const clientInfo = connectedClients.get(clientId);
        if (clientInfo) {
          clientInfo.location = data.location;
          clientInfo.userClientId = data.clientId;
          console.log(`📍 Client ${clientId} registered for location: ${data.location}`);
        }
      }
      
      connectedClients.forEach((clientInfo, id) => {
        if (clientInfo.ws.readyState === 1) {
          if (!data.location || !clientInfo.location || clientInfo.location === data.location) {
            try {
              clientInfo.ws.send(JSON.stringify({
                ...data,
                fromClientId: clientId,
                timestamp: new Date().toISOString()
              }));
            } catch (sendError) {
              console.error('Error sending to WebSocket client:', sendError);
            }
          }
        }
      });
    } catch (error) {
      console.error('❌ Error parsing WebSocket message:', error);
    }
  });
  
  ws.on('close', () => {
    connectedClients.delete(clientId);
    console.log(`❌ Client ${clientId} disconnected`);
    console.log(`📊 Total clients: ${connectedClients.size}`);
  });
  
  ws.on('error', (error) => {
    console.error(`❌ WebSocket error for client ${clientId}:`, error);
    connectedClients.delete(clientId);
  });
});

// Heartbeat
const heartbeatInterval = setInterval(() => {
  wss.clients.forEach((ws) => {
    if (ws.isAlive === false) {
      return ws.terminate();
    }
    ws.isAlive = false;
    ws.ping();
  });
}, 30000);

wss.on('close', () => {
  clearInterval(heartbeatInterval);
});

// Make WebSocket available globally
app.locals.wss = wss;
app.locals.connectedClients = connectedClients;
global.wss = wss;
global.connectedClients = connectedClients;

// Helper function to broadcast to specific location
global.broadcastToLocation = (location, data) => {
  console.log(`📡 Broadcasting to location ${location}:`, data);
  let sentCount = 0;
  
  connectedClients.forEach((clientInfo, clientId) => {
    if (clientInfo.ws.readyState === 1) {
      if (!clientInfo.location || clientInfo.location === location) {
        try {
          clientInfo.ws.send(JSON.stringify({
            ...data,
            timestamp: new Date().toISOString()
          }));
          sentCount++;
        } catch (error) {
          console.error(`Error broadcasting to client ${clientId}:`, error);
        }
      }
    }
  });
  
  console.log(`📤 Broadcast sent to ${sentCount} clients in location ${location}`);
  return sentCount;
};

console.log('✅ WebSocket server initialized on /ws');

// ============================================
// API Routes
// ============================================

// ✅ NEW: Authentication routes (with strict rate limiting)
app.use('/api/auth', authLimiter, authRoutes);

// ✅ NEW: Multi-tenant management routes
app.use('/api/companies', companiesRoutes);
app.use('/api/users', usersRoutes);

// Existing routes
app.use('/api/slack', slackEventsRoutes);
app.use('/api/error-reports', errorReportRoutes);
app.use('/api/chat', chatRoutes);
app.use('/api/dashboard', dashboardRoutes);
app.use('/api/ros', rosProxyRoutes);

// ============================================
// Health Check
// ============================================
app.get('/api/health', (req, res) => {
  res.json({ 
    status: 'OK', 
    timestamp: new Date().toISOString(),
    port: PORT,
    nodeEnv: process.env.NODE_ENV,
    connectedClients: connectedClients.size,
    websocket: 'Active on /ws',
    authentication: 'Enabled', // ✅ NEW
    slack: {
      location1: !!process.env.SLACK_WEBHOOK_URL_LOCATION1 && !!process.env.SLACK_CHANNEL_ID_LOCATION1,
      location2: !!process.env.SLACK_WEBHOOK_URL_LOCATION2 && !!process.env.SLACK_CHANNEL_ID_LOCATION2,
      location3: !!process.env.SLACK_WEBHOOK_URL_LOCATION3 && !!process.env.SLACK_CHANNEL_ID_LOCATION3
    },
    asana: !!(process.env.ASANA_ACCESS_TOKEN && process.env.ASANA_WORKSPACE_ID && process.env.ASANA_PROJECT_ID) ? 'Configured' : 'Not configured'
  });
});

// Root endpoint
app.get('/', (req, res) => {
  res.json({ 
    message: 'Backend API Server',
    websocket: 'Available at wss://operators.intuitivemotion.ai/ws',
    health: '/api/health',
    auth: '/api/auth/login',
    status: 'running'
  });
});

// ============================================
// Error Handling
// ============================================
app.use((err, req, res, next) => {
  console.error('❌ Error:', err);
  const message = process.env.NODE_ENV === 'production' ? 'Internal server error' : err.message;
  res.status(err.status || 500).json({ 
    success: false,
    error: message,
    path: req.path,
    timestamp: new Date().toISOString()
  });
});

// 404 handler
app.use('*', (req, res) => {
  res.status(404).json({ 
    success: false,
    error: 'Route not found',
    path: req.originalUrl
  });
});

// ============================================
// Start Server
// ============================================
async function startServer() {
  try {
    await initDatabase();
    console.log('✅ Database initialized successfully');
    
    server.listen(PORT, '0.0.0.0', () => {
      console.log('\n🚀 ====================================');
      console.log(`🚀 Server running on port ${PORT}`);
      console.log(`🚀 Environment: ${process.env.NODE_ENV || 'development'}`);
      console.log('🚀 ====================================');
      console.log(`📊 Health: http://localhost:${PORT}/api/health`);
      console.log(`🔐 Auth: http://localhost:${PORT}/api/auth/login`); // ✅ NEW
      console.log(`🔔 Slack: https://operators.intuitivemotion.ai/api/slack/events`);
      console.log(`🌐 WebSocket: wss://operators.intuitivemotion.ai/ws`);
      console.log(`📡 Internal: ws://localhost:${PORT}/ws`);
      console.log('\n📍 Slack Configuration:');
      console.log(`   Location 1: ${process.env.SLACK_WEBHOOK_URL_LOCATION1 ? '✅' : '❌'}`);
      console.log(`   Location 2: ${process.env.SLACK_WEBHOOK_URL_LOCATION2 ? '✅' : '❌'}`);
      console.log(`   Location 3: ${process.env.SLACK_WEBHOOK_URL_LOCATION3 ? '✅' : '❌'}`);
      console.log(`   Bot Token: ${process.env.SLACK_BOT_TOKEN ? '✅' : '❌'}`);
      console.log('\n🔐 Authentication System: ✅ ENABLED'); // ✅ NEW
    });
  } catch (error) {
    console.error('❌ Failed to start server:', error);
    process.exit(1);
  }
}

// ============================================
// Graceful Shutdown
// ============================================
const shutdown = (signal) => {
  console.log(`\n👋 ${signal} received, closing server gracefully...`);
  wss.clients.forEach((client) => {
    client.close(1000, 'Server shutting down');
  });
  server.close(() => {
    console.log('✅ Server closed');
    process.exit(0);
  });
  setTimeout(() => {
    console.error('⚠️  Forced shutdown');
    process.exit(1);
  }, 10000);
};

process.on('SIGTERM', () => shutdown('SIGTERM'));
process.on('SIGINT', () => shutdown('SIGINT'));

startServer();

export { app, server, wss };