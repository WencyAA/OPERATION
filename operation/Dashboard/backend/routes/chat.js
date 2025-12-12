import express from 'express';
import { getDatabase } from '../database/init.js';
import { sendChatMessageNotification } from '../utils/slack.js';

const router = express.Router();

// GET /api/chat/messages - Get chat messages
router.get('/messages', async (req, res) => {
  try {
    const db = getDatabase();
    const { limit = 100, offset = 0, clientId, location } = req.query;

    let query = 'SELECT * FROM chat_messages';
    const params = [];
    const conditions = [];
    

    // get messages by clientId (including 'slack-support' messages)
    if (clientId) {
      conditions.push('(client_id = ? OR client_id = ?)');
      params.push(clientId, 'slack-support');
    }

    if (location) {
      conditions.push('location = ?');
      params.push(location);
    }

    if (conditions.length > 0) {
      query += ' WHERE ' + conditions.join(' AND ');
    }

    query += ' ORDER BY timestamp ASC LIMIT ? OFFSET ?';
    params.push(parseInt(limit), parseInt(offset));

    console.log(' Fetching messages with query:', query);

    db.all(query, params, (err, rows) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch chat messages' });
      }

      console.log(`✅ Found ${rows.length} messages (user + bot replies)`);
      db.close();
      res.json({ messages: rows });
    });
  } catch (error) {
    console.error('Error fetching chat messages:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// POST /api/chat/messages - Send a chat message (user only)
router.post('/messages', async (req, res) => {
  try {
    const { message, clientId, sender = 'user', location = 'location1' } = req.body;

    if (!message || !clientId) {
      return res.status(400).json({ error: 'Message and clientId are required' });
    }

    console.log(`📨 User message for ${location} from ${clientId}`);

    const db = getDatabase();
    const query = `
      INSERT INTO chat_messages (client_id, message, sender, location)
      VALUES (?, ?, ?, ?)
    `;

    db.run(query, [clientId, message, sender, location], function(err) {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to save message' });
      }

      const messageId = this.lastID;

      res.json({
        id: messageId,
        message: 'Message sent successfully',
        timestamp: new Date().toISOString(),
        location
      });

      // Send to Slack if it's a user message
      if (sender === 'user') {
        console.log(`📤 Sending to Slack for ${location}...`);
        sendChatMessageNotification(message, clientId, location).then(result => {
          if (result.success) {
            console.log(`✅ Slack notification sent for message ${messageId}`);
            
            db.run(
              'UPDATE chat_messages SET slack_message_id = ?, is_sent_to_slack = 1 WHERE id = ?',
              [result.response?.ts || 'sent', messageId],
              (updateErr) => {
                if (updateErr) {
                  console.error('Failed to update Slack message ID:', updateErr);
                }
                db.close();
              }
            );
          } else {
            console.error(`❌ Failed to send Slack notification:`, result.error);
            db.close();
          }
        }).catch(err => {
          console.error('Error in Slack notification:', err);
          db.close();
        });
      } else {
        db.close();
      }
    });
  } catch (error) {
    console.error('Error sending message:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/chat/clients - Get connected clients info
router.get('/clients', (req, res) => {
  try {
    const connectedClients = req.app.locals.connectedClients;
    const clientInfo = Array.from(connectedClients.keys()).map(clientId => ({
      clientId,
      connected: true,
      connectedAt: new Date().toISOString()
    }));

    res.json({
      connectedClients: clientInfo,
      totalConnected: connectedClients.size
    });
  } catch (error) {
    console.error('Error fetching client info:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// POST /api/chat/broadcast - Broadcast message to all connected clients
router.post('/broadcast', async (req, res) => {
  try {
    const { message, type = 'notification', location } = req.body;

    if (!message) {
      return res.status(400).json({ error: 'Message is required' });
    }

    const connectedClients = req.app.locals.connectedClients;
    const broadcastData = {
      type,
      message,
      timestamp: new Date().toISOString(),
      from: 'system',
      location
    };

    let sentCount = 0;
    connectedClients.forEach((client, clientId) => {
      if (client.readyState === 1) {
        try {
          client.send(JSON.stringify(broadcastData));
          sentCount++;
        } catch (error) {
          console.error(`Error sending to client ${clientId}:`, error);
          connectedClients.delete(clientId);
        }
      }
    });

    res.json({
      message: 'Broadcast sent successfully',
      sentTo: sentCount,
      totalClients: connectedClients.size
    });
  } catch (error) {
    console.error('Error broadcasting message:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/chat/stats - Get chat statistics


router.get('/stats', async (req, res) => {
  try {
    const db = getDatabase();
    const { location } = req.query;

    let statsQuery = `
      SELECT 
        DATE(timestamp) as date,
        location,
        COUNT(*) as message_count,
        COUNT(CASE WHEN sender = 'user' THEN 1 END) as user_messages,
        COUNT(CASE WHEN sender = 'bot' THEN 1 END) as bot_messages
      FROM chat_messages 
      WHERE timestamp >= datetime('now', '-30 days')
    `;

    const params = [];
    if (location) {
      statsQuery += ' AND location = ?';
      params.push(location);
    }

    statsQuery += ' GROUP BY DATE(timestamp), location ORDER BY date DESC';

    db.all(statsQuery, params, (err, rows) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch chat statistics' });
      }

      let totalMessagesQuery = `
        SELECT 
          location,
          COUNT(*) as total_messages,
          COUNT(DISTINCT client_id) as unique_clients,
          COUNT(CASE WHEN is_sent_to_slack = 1 THEN 1 END) as slack_messages
        FROM chat_messages
      `;

      const totalParams = [];
      if (location) {
        totalMessagesQuery += ' WHERE location = ?';
        totalParams.push(location);
      }

      totalMessagesQuery += ' GROUP BY location';

      db.all(totalMessagesQuery, totalParams, (err, totalStats) => {
        if (err) {
          console.error('Database error:', err);
          db.close();
          return res.status(500).json({ error: 'Failed to fetch total statistics' });
        }

        db.close();
        res.json({
          dailyStats: rows,
          totalStats
        });
      });
    });
  } catch (error) {
    console.error('Error fetching chat statistics:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

export default router;