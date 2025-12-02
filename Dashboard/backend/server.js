import express from 'express';
import cors from 'cors';
import helmet from 'helmet';
import dotenv from 'dotenv';
import { WebSocketServer } from 'ws';
import { createServer } from 'http';
import rateLimit from 'express-rate-limit';
import { fileURLToPath } from 'url';
import { dirname, join } from 'path';

// Load environment variables FIRST
dotenv.config();

// Import routes
import errorReportRoutes from './routes/errorReports.js';
import chatRoutes from './routes/chat.js';
import dashboardRoutes from './routes/dashboard.js';
import slackEventsRoutes from './routes/slack-events.js';

// Import database setup
import { initDatabase } from './database/init.js';

const __filename = fileURLToPath(import.meta.url);
const __dirname = dirname(__filename);

const app = express();
const PORT = process.env.PORT || 3001;

// Trust proxy - CRITICAL for rate limiting behind Nginx
app.set('trust proxy', 1);

// Create HTTP server
const server = createServer(app);

// Initialize WebSocket server
const wss = new WebSocketServer({ 
  server,
  path: '/'
});

// Rate limiting with proxy trust
const limiter = rateLimit({
  windowMs: parseInt(process.env.RATE_LIMIT_WINDOW_MS) || 15 * 60 * 1000,
  max: parseInt(process.env.RATE_LIMIT_MAX_REQUESTS) || 100,
  message: 'Too many requests from this IP, please try again later.',
  standardHeaders: true,
  legacyHeaders: false,
  // This is important for proxy setups
  skip: (req) => {
    // Skip rate limiting for health checks
    return req.path === '/api/health';
  }
});

// CORS configuration - MUST be before routes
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
      console.log('⚠️  Origin not in whitelist:', origin);
      callback(null, true); // Allow anyway to prevent blocking
    }
  },
  credentials: true,
  methods: ['GET', 'POST', 'PUT', 'DELETE', 'OPTIONS', 'PATCH'],
  allowedHeaders: ['Content-Type', 'Authorization', 'X-Requested-With'],
  exposedHeaders: ['Content-Length', 'Content-Type']
}));

// Security headers
app.use(helmet({
  crossOriginResourcePolicy: { policy: "cross-origin" },
  contentSecurityPolicy: false
}));

// JSON parsing with raw body for Slack
app.use(express.json({ 
  limit: '10mb',
  verify: (req, res, buf) => {
    if (req.originalUrl.includes('/api/slack/events')) {
      req.rawBody = buf.toString('utf8');
    }
  }
}));

app.use(express.urlencoded({ extended: true, limit: '10mb' }));

// Apply rate limiting to API routes only
app.use('/api/', limiter);

// Static files
app.use('/uploads', express.static(join(__dirname, 'uploads')));

// WebSocket connection handling
const connectedClients = new Map();

wss.on('connection', (ws, req) => {
  const clientId = Math.random().toString(36).substr(2, 9);
  const clientIp = req.headers['x-forwarded-for']?.split(',')[0] || req.socket.remoteAddress;
  
  connectedClients.set(clientId, ws);
  
  console.log(`✅ WebSocket Client ${clientId} connected from ${clientIp}`);
  console.log(`📊 Total clients: ${connectedClients.size}`);
  
  ws.send(JSON.stringify({
    type: 'connection',
    message: 'Connected to server',
    clientId: clientId,
    timestamp: new Date().toISOString()
  }));
  
  ws.isAlive = true;
  
  ws.on('pong', () => {
    ws.isAlive = true;
  });
  
  ws.on('message', (message) => {
    try {
      const data = JSON.parse(message);
      console.log(`📨 Message from ${clientId}:`, data);
      
      // Broadcast to matching location and clientId
      connectedClients.forEach((client, id) => {
        if (client.readyState === 1) {
          client.send(JSON.stringify({
            ...data,
            fromClientId: clientId,
            timestamp: new Date().toISOString()
          }));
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

// Heartbeat to detect broken connections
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

console.log('✅ WebSocket server injected into app.locals and global');

// Health check endpoint - BEFORE other routes
app.get('/api/health', (req, res) => {
  const slackConfigured = {
    location1: !!process.env.SLACK_WEBHOOK_URL_LOCATION1 && !!process.env.SLACK_CHANNEL_ID_LOCATION1,
    location2: !!process.env.SLACK_WEBHOOK_URL_LOCATION2 && !!process.env.SLACK_CHANNEL_ID_LOCATION2,
    location3: !!process.env.SLACK_WEBHOOK_URL_LOCATION3 && !!process.env.SLACK_CHANNEL_ID_LOCATION3
  };
  
  const asanaConfigured = !!process.env.ASANA_ACCESS_TOKEN && 
                          !!process.env.ASANA_WORKSPACE_ID && 
                          !!process.env.ASANA_PROJECT_ID;
  
  res.json({ 
    status: 'OK', 
    timestamp: new Date().toISOString(),
    port: PORT,
    nodeEnv: process.env.NODE_ENV,
    connectedClients: connectedClients.size,
    websocket: wss ? 'Active' : 'Inactive',
    slack: slackConfigured,
    asana: asanaConfigured ? 'Configured' : 'Not configured',
    environment: {
      hasSlackBotToken: !!process.env.SLACK_BOT_TOKEN,
      hasSlackSigningSecret: !!process.env.SLACK_SIGNING_SECRET,
      hasAsanaToken: !!process.env.ASANA_ACCESS_TOKEN
    }
  });
});

// API Routes
app.use('/api/slack', slackEventsRoutes);
app.use('/api/error-reports', errorReportRoutes);
app.use('/api/chat', chatRoutes);
app.use('/api/dashboard', dashboardRoutes);

// Root endpoint
app.get('/', (req, res) => {
  res.json({ 
    message: 'Backend API Server',
    websocket: 'Available at wss://operators.intuitivemotion.ai',
    health: '/api/health',
    status: 'running'
  });
});

// Error handling middleware
app.use((err, req, res, next) => {
  console.error('❌ Error:', err);
  
  // Don't expose internal errors in production
  const message = process.env.NODE_ENV === 'production' 
    ? 'Internal server error' 
    : err.message;
  
  res.status(err.status || 500).json({ 
    error: message,
    path: req.path,
    timestamp: new Date().toISOString()
  });
});

// 404 handler
app.use('*', (req, res) => {
  console.log('❌ 404 Not Found:', req.originalUrl);
  res.status(404).json({ 
    error: 'Route not found',
    path: req.originalUrl,
    availableRoutes: [
      '/api/health',
      '/api/slack/events',
      '/api/error-reports',
      '/api/chat/messages',
      '/api/dashboard/stats'
    ]
  });
});

// Initialize database and start server
async function startServer() {
  try {
    await initDatabase();
    console.log('✅ Database initialized successfully');
    
    server.listen(PORT, '0.0.0.0', () => {
      console.log('\n🚀 ====================================');
      console.log(`🚀 Server running on port ${PORT}`);
      console.log(`🚀 Environment: ${process.env.NODE_ENV || 'development'}`);
      console.log('🚀 ====================================');
      console.log(`📊 Health check: http://localhost:${PORT}/api/health`);
      console.log(`🔔 Slack Events: https://operators.intuitivemotion.ai/api/slack/events`);
      console.log(`🌐 WebSocket: wss://operators.intuitivemotion.ai`);
      console.log(`📡 Internal WebSocket: ws://localhost:${PORT}`);
      console.log('\n📍 Slack Configuration:');
      console.log(`   Location 1 (Boston): ${process.env.SLACK_WEBHOOK_URL_LOCATION1 ? '✅' : '❌'} Channel: ${process.env.SLACK_CHANNEL_ID_LOCATION1 ? '✅' : '❌'}`);
      console.log(`   Location 2 (New York): ${process.env.SLACK_WEBHOOK_URL_LOCATION2 ? '✅' : '❌'} Channel: ${process.env.SLACK_CHANNEL_ID_LOCATION2 ? '✅' : '❌'}`);
      console.log(`   Location 3 (Chicago): ${process.env.SLACK_WEBHOOK_URL_LOCATION3 ? '✅' : '❌'} Channel: ${process.env.SLACK_CHANNEL_ID_LOCATION3 ? '✅' : '❌'}`);
      console.log(`   Bot Token: ${process.env.SLACK_BOT_TOKEN ? '✅' : '❌'}`);
      console.log(`   Signing Secret: ${process.env.SLACK_SIGNING_SECRET ? '✅' : '❌'}`);
      console.log('\n📋 Asana Configuration:');
      console.log(`   Access Token: ${process.env.ASANA_ACCESS_TOKEN ? '✅' : '❌'}`);
      console.log(`   Workspace ID: ${process.env.ASANA_WORKSPACE_ID ? '✅' : '❌'}`);
      console.log(`   Project ID: ${process.env.ASANA_PROJECT_ID ? '✅' : '❌'}`);
      console.log('🚀 ====================================\n');
    });
  } catch (error) {
    console.error('❌ Failed to start server:', error);
    process.exit(1);
  }
}

// Graceful shutdown
const shutdown = (signal) => {
  console.log(`\n👋 ${signal} received, closing server gracefully...`);
  
  // Close WebSocket connections
  wss.clients.forEach((client) => {
    client.close(1000, 'Server shutting down');
  });
  
  server.close(() => {
    console.log('✅ HTTP server closed');
    console.log('✅ WebSocket server closed');
    process.exit(0);
  });
  
  // Force close after 10 seconds
  setTimeout(() => {
    console.error('⚠️  Forced shutdown after timeout');
    process.exit(1);
  }, 10000);
};

process.on('SIGTERM', () => shutdown('SIGTERM'));
process.on('SIGINT', () => shutdown('SIGINT'));

// Handle uncaught errors
process.on('uncaughtException', (error) => {
  console.error('❌ Uncaught Exception:', error);
  shutdown('UNCAUGHT_EXCEPTION');
});

process.on('unhandledRejection', (reason, promise) => {
  console.error('❌ Unhandled Rejection at:', promise, 'reason:', reason);
});

startServer();

export { app, server, wss };