import express from 'express';
import cors from 'cors';
import helmet from 'helmet';
import dotenv from 'dotenv';
import { WebSocketServer } from 'ws';
import { createServer } from 'http';
import rateLimit from 'express-rate-limit';
import { fileURLToPath } from 'url';
import { dirname, join } from 'path';

// Load environment variables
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
const PORT = process.env.PORT || 5000;

// Create HTTP server
const server = createServer(app);

// Initialize WebSocket server on the same server
const wss = new WebSocketServer({ 
  server,
  path: '/'  // Accept WebSocket connections on root path
});

// Rate limiting
const limiter = rateLimit({
  windowMs: parseInt(process.env.RATE_LIMIT_WINDOW_MS) || 15 * 60 * 1000,
  max: parseInt(process.env.RATE_LIMIT_MAX_REQUESTS) || 100,
  message: 'Too many requests from this IP, please try again later.'
});

// CORS configuration
app.use(cors({
  origin: function(origin, callback) {
    const allowedOrigins = [
      'https://operators.intuitivemotion.ai',
      'http://localhost:5173',
      'http://localhost:3000'
    ];
    
    // Allow requests with no origin (mobile apps, curl, etc.)
    if (!origin) return callback(null, true);
    
    if (allowedOrigins.indexOf(origin) !== -1) {
      callback(null, true);
    } else {
      console.log('❌ Blocked origin:', origin);
      callback(null, true); // Allow anyway for development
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

// JSON parsing with raw body capture for Slack signature verification
app.use(express.json({ 
  limit: '10mb',
  verify: (req, res, buf) => {
    if (req.originalUrl.includes('/api/slack/events')) {
      req.rawBody = buf.toString('utf8');
    }
  }
}));

app.use(express.urlencoded({ extended: true, limit: '10mb' }));
app.use(limiter);

// Static files for uploads
app.use('/uploads', express.static(join(__dirname, 'uploads')));

// WebSocket connection handling
const connectedClients = new Map();

wss.on('connection', (ws, req) => {
  const clientId = Math.random().toString(36).substr(2, 9);
  const clientIp = req.headers['x-forwarded-for'] || req.socket.remoteAddress;
  
  connectedClients.set(clientId, ws);
  
  console.log(`✅ WebSocket Client ${clientId} connected from ${clientIp}`);
  console.log(`📊 Total clients: ${connectedClients.size}`);
  
  // Send welcome message
  ws.send(JSON.stringify({
    type: 'connection',
    message: 'Connected to server',
    clientId: clientId,
    timestamp: new Date().toISOString()
  }));
  
  ws.on('message', (message) => {
    try {
      const data = JSON.parse(message);
      console.log(`📨 Message from ${clientId}:`, data);
      
      // Broadcast to all connected clients
      connectedClients.forEach((client, id) => {
        if (client.readyState === 1) { // WebSocket.OPEN
          client.send(JSON.stringify({
            ...data,
            clientId,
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
  
  // Heartbeat to keep connection alive
  const heartbeat = setInterval(() => {
    if (ws.readyState === 1) {
      ws.ping();
    } else {
      clearInterval(heartbeat);
    }
  }, 30000);
  
  ws.on('pong', () => {
    console.log(`💓 Heartbeat from ${clientId}`);
  });
});

// Make WebSocket server available to routes
app.locals.wss = wss;
app.locals.connectedClients = connectedClients;
global.wss = wss;
global.connectedClients = connectedClients;

console.log('✅ WebSocket server initialized');

// Routes
app.use('/api/slack', slackEventsRoutes);
app.use('/api/error-reports', errorReportRoutes);
app.use('/api/chat', chatRoutes);
app.use('/api/dashboard', dashboardRoutes);

// Health check endpoint
app.get('/api/health', (req, res) => {
  res.json({ 
    status: 'OK', 
    timestamp: new Date().toISOString(),
    port: PORT,
    connectedClients: connectedClients.size,
    websocket: wss ? 'Active' : 'Inactive',
    locations: {
      location1: process.env.SLACK_WEBHOOK_URL_LOCATION1 ? 'Configured' : 'Not configured',
      location2: process.env.SLACK_WEBHOOK_URL_LOCATION2 ? 'Configured' : 'Not configured',
      location3: process.env.SLACK_WEBHOOK_URL_LOCATION3 ? 'Configured' : 'Not configured'
    }
  });
});

// Root endpoint (for testing)
app.get('/', (req, res) => {
  res.json({ 
    message: 'Backend API Server',
    websocket: 'Available at wss://operators.intuitivemotion.ai',
    health: '/api/health'
  });
});

// Error handling middleware
app.use((err, req, res, next) => {
  console.error('❌ Error:', err);
  res.status(500).json({ 
    error: 'Internal server error',
    message: process.env.NODE_ENV === 'development' ? err.message : 'Something went wrong'
  });
});

// 404 handler
app.use('*', (req, res) => {
  res.status(404).json({ 
    error: 'Route not found',
    path: req.originalUrl 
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
      console.log('🚀 ====================================');
      console.log(`📊 Health check: http://localhost:${PORT}/api/health`);
      console.log(`🔔 Slack Events: https://operators.intuitivemotion.ai/api/slack/events`);
      console.log(`🌐 WebSocket: wss://operators.intuitivemotion.ai`);
      console.log(`📡 Internal WebSocket: ws://localhost:${PORT}`);
      console.log('\n📍 Configured Locations:');
      console.log(`   Location 1 (Boston): ${process.env.SLACK_WEBHOOK_URL_LOCATION1 ? '✅' : '❌'}`);
      console.log(`   Location 2 (New York): ${process.env.SLACK_WEBHOOK_URL_LOCATION2 ? '✅' : '❌'}`);
      console.log(`   Location 3 (Chicago): ${process.env.SLACK_WEBHOOK_URL_LOCATION3 ? '✅' : '❌'}`);
      console.log('🚀 ====================================\n');
    });
  } catch (error) {
    console.error('❌ Failed to start server:', error);
    process.exit(1);
  }
}

// Graceful shutdown
process.on('SIGTERM', () => {
  console.log('👋 SIGTERM received, closing server gracefully...');
  server.close(() => {
    console.log('✅ Server closed');
    process.exit(0);
  });
});

process.on('SIGINT', () => {
  console.log('👋 SIGINT received, closing server gracefully...');
  server.close(() => {
    console.log('✅ Server closed');
    process.exit(0);
  });
});

startServer();

export { app, server, wss };