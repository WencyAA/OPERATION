# Robot Management System Backend

This is the Node.js backend for the Robot Management System, providing APIs for error reporting, real-time chat, and dashboard functionality.

## Features

- **Error Reporting API**: Submit and manage error reports with file attachments
- **Real-time Chat**: WebSocket-based chat system with Slack integration
- **Dashboard API**: Robot status and system health monitoring
- **Slack Integration**: Automatic notifications via Slack webhooks
- **File Upload**: Support for image, PDF, and text file attachments
- **SQLite Database**: Lightweight database for data persistence

## Prerequisites

- Node.js (v16 or higher)
- npm or yarn

## Installation

1. Navigate to the backend directory:
```bash
cd backend
```

2. Install dependencies:
```bash
npm install
```

3. Copy environment variables:
```bash
cp .env.example .env
```

4. Update the `.env` file with your configuration:
```env
PORT=3001
NODE_ENV=development
DB_PATH=./database.sqlite
SLACK_WEBHOOK_URL=your_slack_webhook_url_here
CORS_ORIGIN=http://localhost:5173
```

## Running the Server

### Development Mode
```bash
npm run dev
```

### Production Mode
```bash
npm start
```

The server will start on `http://localhost:3001` by default.

## API Endpoints

### Error Reports
- `GET /api/error-reports` - Get all error reports
- `GET /api/error-reports/:id` - Get specific error report
- `POST /api/error-reports` - Create new error report
- `PUT /api/error-reports/:id/status` - Update report status
- `GET /api/error-reports/stats` - Get report statistics

### Chat
- `GET /api/chat/messages` - Get chat messages
- `POST /api/chat/messages` - Send chat message
- `GET /api/chat/clients` - Get connected clients
- `POST /api/chat/broadcast` - Broadcast message
- `GET /api/chat/stats` - Get chat statistics

### Dashboard
- `GET /api/dashboard/overview` - Get dashboard overview
- `GET /api/dashboard/recent-activity` - Get recent activity
- `GET /api/dashboard/robot-status` - Get robot status
- `POST /api/dashboard/robot-data` - Update robot data
- `GET /api/dashboard/system-health` - Get system health

### Health Check
- `GET /api/health` - Server health check

## WebSocket Connection

The server supports WebSocket connections for real-time communication:

```javascript
const ws = new WebSocket('ws://localhost:3001');

ws.onopen = () => {
  console.log('Connected to server');
};

ws.onmessage = (event) => {
  const data = JSON.parse(event.data);
  console.log('Received:', data);
};

// Send a message
ws.send(JSON.stringify({
  type: 'message',
  message: 'Hello from client',
  clientId: 'unique-client-id'
}));
```

## Slack Integration

The backend automatically sends notifications to Slack when:
- New error reports are submitted
- Error report status is updated
- New chat messages are received

Configure your Slack webhook URL in the `.env` file:
```env
SLACK_WEBHOOK_URL=https://hooks.slack.com/services/YOUR/SLACK/WEBHOOK
```

## File Uploads

The system supports file uploads for error reports:
- Maximum file size: 10MB
- Allowed types: PNG, JPG, JPEG, PDF, TXT, LOG
- Files are stored in the `uploads/` directory

## Database

The system uses SQLite for data persistence. The database file is created automatically on first run.

### Tables
- `error_reports` - Error report data
- `chat_messages` - Chat message history
- `dashboard_data` - Robot status data
- `system_settings` - System configuration

## Development

### Project Structure
```
backend/
├── database/
│   └── init.js          # Database initialization
├── routes/
│   ├── errorReports.js  # Error report routes
│   ├── chat.js         # Chat routes
│   └── dashboard.js     # Dashboard routes
├── utils/
│   └── slack.js         # Slack integration
├── uploads/             # File upload directory
├── server.js           # Main server file
└── package.json        # Dependencies
```

### Adding New Features

1. Create new route files in the `routes/` directory
2. Add database tables in `database/init.js`
3. Update the main server file to include new routes
4. Test endpoints using the provided API documentation

## Testing

Run the test suite:
```bash
npm test
```

## Production Deployment

1. Set `NODE_ENV=production` in your environment
2. Use a process manager like PM2:
```bash
npm install -g pm2
pm2 start server.js --name "robot-backend"
```

3. Configure reverse proxy (nginx/Apache) for production
4. Set up SSL certificates for HTTPS
5. Configure database backups

## Troubleshooting

### Common Issues

1. **Port already in use**: Change the PORT in `.env` file
2. **Database errors**: Check file permissions for SQLite database
3. **Slack notifications not working**: Verify webhook URL is correct
4. **File upload issues**: Check uploads directory permissions

### Logs

Check the console output for detailed error messages and connection status.

## Support

For issues and questions, please check the logs and ensure all environment variables are properly configured.