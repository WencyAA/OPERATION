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
const PORT = process.env.PORT || 3001;


// Create HTTP server
const server = createServer(app);

// Initialize WebSocket server
const wss = new WebSocketServer({ server });

// Rate limiting
const limiter = rateLimit({
  windowMs: parseInt(process.env.RATE_LIMIT_WINDOW_MS) || 15 * 60 * 1000,
  max: parseInt(process.env.RATE_LIMIT_MAX_REQUESTS) || 100,
  message: 'Too many requests from this IP, please try again later.'
});

// Middleware
app.use(helmet());
app.use(cors({
  origin: [
    'https://operators.intuitivemotion.ai',
    'http://localhost:5173',  
    'http://localhost:3000'
  ],
  credentials: true,
  methods: ['GET', 'POST', 'PUT', 'DELETE', 'OPTIONS'],
  allowedHeaders: ['Content-Type', 'Authorization']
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
  connectedClients.set(clientId, ws);
  
  console.log(`✅ Client ${clientId} connected. Total clients: ${connectedClients.size}`);
  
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
      console.error('Error parsing WebSocket message:', error);
    }
  });
  
  ws.on('close', () => {
    connectedClients.delete(clientId);
    console.log(`❌ Client ${clientId} disconnected. Total clients: ${connectedClients.size}`);
  });
  
  ws.on('error', (error) => {
    console.error(`WebSocket error for client ${clientId}:`, error);
    connectedClients.delete(clientId);
  });
});

// Make WebSocket server available to routes
app.locals.wss = wss;
app.locals.connectedClients = connectedClients;
global.wss = wss;
global.connectedClients = connectedClients;

console.log('✅ WebSocket server injected into app.locals and global');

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
    connectedClients: connectedClients.size,
    websocket: wss ? 'Active' : 'Inactive',
    locations: {
      location1: process.env.SLACK_WEBHOOK_URL_LOCATION1 ? 'Configured' : 'Not configured',
      location2: process.env.SLACK_WEBHOOK_URL_LOCATION2 ? 'Configured' : 'Not configured',
      location3: process.env.SLACK_WEBHOOK_URL_LOCATION3 ? 'Configured' : 'Not configured'
    }
  });
});

// Error handling middleware
app.use((err, req, res, next) => {
  console.error('Error:', err);
  res.status(500).json({ 
    error: 'Internal server error',
    message: process.env.NODE_ENV === 'development' ? err.message : 'Something went wrong'
  });
});

// 404 handler
app.use('*', (req, res) => {
  res.status(404).json({ error: 'Route not found' });
});

// Initialize database and start server
async function startServer() {
  try {
    await initDatabase();
    console.log('✅ Database initialized successfully');
    
    server.listen(PORT, () => {
      console.log(`\n🚀 Server running on port ${PORT}`);
      console.log(`📊 Health check: http://localhost:${PORT}/api/health`);
      console.log(`🔔 Slack Events: https://your-cloudflare-url.com/api/slack/events`);
      console.log(`🌐 WebSocket: ws://localhost:${PORT}`);
      console.log(`\n📍 Configured Locations:`);
      console.log(`   Location 1 (Boston): ${process.env.SLACK_WEBHOOK_URL_LOCATION1 ? '✅' : '❌'}`);
      console.log(`   Location 2 (New York): ${process.env.SLACK_WEBHOOK_URL_LOCATION2 ? '✅' : '❌'}`);
      console.log(`   Location 3 (Chicago): ${process.env.SLACK_WEBHOOK_URL_LOCATION3 ? '✅' : '❌'}\n`);
    });
  } catch (error) {
    console.error('❌ Failed to start server:', error);
    process.exit(1);
  }
}

startServer();

export { app, server, wss };