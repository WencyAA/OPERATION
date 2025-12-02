import express from 'express';
import crypto from 'crypto';
import { getDatabase } from '../database/init.js';
import { createAsanaTask, addAsanaComment, updateAsanaTaskStatus } from '../utils/asana.js';
import { updateSlackMessage, getSlackChannelByLocation, sendSlackMessageWithBot } from '../utils/slack.js';

const router = express.Router();

function verifySlackRequest(req, res, next) {
  const slackSignature = req.headers['x-slack-signature'];
  const timestamp = req.headers['x-slack-request-timestamp'];
  const signingSecret = process.env.SLACK_SIGNING_SECRET;

  if (!slackSignature || !timestamp || !signingSecret) {
    console.warn('⚠️  Missing Slack signature headers or signing secret');
    return res.status(400).send('Missing Slack signature headers');
  }

  const currentTime = Math.floor(Date.now() / 1000);
  if (Math.abs(currentTime - timestamp) > 60 * 5) {
    return res.status(400).send('Request too old');
  }

  const sigBasestring = `v0:${timestamp}:${req.rawBody}`;
  const mySignature = 'v0=' + crypto
    .createHmac('sha256', signingSecret)
    .update(sigBasestring)
    .digest('hex');

  if (crypto.timingSafeEqual(
    Buffer.from(mySignature, 'utf8'),
    Buffer.from(slackSignature, 'utf8')
  )) {
    next();
  } else {
    res.status(400).send('Invalid signature');
  }
}

router.post('/events', async (req, res) => {
  const { type, challenge, event } = req.body;

  console.log('📨 Received Slack event:', type);

  if (type === 'url_verification') {
    console.log('✅ URL verification challenge received');
    return res.json({ challenge });
  }

  if (type === 'event_callback' && event) {
    res.sendStatus(200);

    if (event.bot_id || event.subtype === 'bot_message') {
      console.log('⏭️  Ignoring bot message');
      return;
    }

    if (event.type === 'message' && event.text) {
      console.log('💬 Message from Slack:', event.text);
      console.log('   Channel:', event.channel);
      console.log('   User:', event.user);

      try {
        const channelToLocation = {
          [process.env.SLACK_CHANNEL_ID_LOCATION1]: 'location1',
          [process.env.SLACK_CHANNEL_ID_LOCATION2]: 'location2',
          [process.env.SLACK_CHANNEL_ID_LOCATION3]: 'location3',
        };

        const location = channelToLocation[event.channel] || 'location1';
        console.log(`📍 Message is from ${location}`);

        const db = getDatabase();
        const query = `
          INSERT INTO chat_messages (client_id, message, sender, location, slack_message_id, is_sent_to_slack)
          VALUES (?, ?, ?, ?, ?, ?)
        `;

        const supportClientId = 'slack-support';

        db.run(query, [supportClientId, event.text, 'bot', location, event.ts, 1], function(err) {
          if (err) {
            console.error('❌ Database error:', err);
            db.close();
            return;
          }

          const messageId = this.lastID;
          console.log('✅ Slack message saved to database, ID:', messageId);

          // Broadcast using the global function
          const broadcastData = {
            type: 'message',
            message: event.text,
            text: event.text,
            sender: 'bot',
            clientId: supportClientId,
            location: location,
            from: 'slack',
            id: messageId
          };

          // Use global broadcast function
          if (global.broadcastToLocation) {
            const sentCount = global.broadcastToLocation(location, broadcastData);
            console.log(`📤 Broadcast sent to ${sentCount} clients in ${location}`);
          } else {
            console.warn('⚠️  global.broadcastToLocation not available');
          }

          db.close();
        });
      } catch (error) {
        console.error('❌ Error processing Slack message:', error);
      }
    }
  }

  return;
});

router.post('/interactive', async (req, res) => {
  try {
    console.log('=== Interactive Request Received ===');
    res.status(200).send();
    
    if (!req.body.payload) {
      console.log('❌ No payload found in request body');
      return;
    }
    
    let payload;
    try {
      payload = JSON.parse(req.body.payload);
      console.log('✅ Payload parsed successfully');
      console.log('   Type:', payload.type);
      console.log('   User:', payload.user?.name || payload.user?.username);
    } catch (parseError) {
      console.error('❌ Failed to parse payload:', parseError.message);
      return;
    }
    
    if (payload.type === 'block_actions' && payload.actions && payload.actions.length > 0) {
      const action = payload.actions[0];
      const actionId = action.action_id;
      
      console.log('🎯 Action ID:', actionId);
      
      let value;
      try {
        value = JSON.parse(action.value);
        console.log('✅ Action value:', value);
      } catch (valueError) {
        console.error('❌ Failed to parse action value:', valueError.message);
        return;
      }
      
      const { reportId, location } = value;
      const userName = payload.user.name || payload.user.username;
      
      console.log(`✅ Processing: ${actionId} | Report #${reportId} | Location: ${location} | User: ${userName}`);

      switch (actionId) {
        case 'investigate_report':
          await handleInvestigateReport(reportId, location, userName, payload);
          break;
        case 'resolve_report':
          await handleResolveReport(reportId, location, userName, payload);
          break;
        default:
          console.log(`❌ Unknown action ID: ${actionId}`);
      }
    }
  } catch (error) {
    console.error('❌ Error in interactive handler:', error.message);
  }
});

async function handleInvestigateReport(reportId, location, userName, payload) {
  const db = getDatabase();
  
  try {
    console.log(`  📝 Starting investigation for report #${reportId}`);
    
    db.get('SELECT * FROM error_reports WHERE id = ?', [reportId], async (err, report) => {
      if (err || !report) {
        console.error('  ❌ Error fetching report:', err);
        db.close();
        return;
      }

      if (report.status === 'resolved' || report.status === 'closed') {
        console.log(`  ⚠️  Report is ${report.status}, cannot change status`);
        await updateSlackMessageWithStatus(payload, report, '⚠️ Cannot Change Status', userName, `This report is already ${report.status.toUpperCase()}`);
        db.close();
        return;
      }

      const updateQuery = `
        UPDATE error_reports 
        SET status = 'investigating', 
            assigned_to = ?,
            updated_at = CURRENT_TIMESTAMP
        WHERE id = ?
      `;
      
      db.run(updateQuery, [userName, reportId], function(err) {
        if (err) {
          console.error('  ❌ Database error:', err);
          db.close();
          return;
        }

        console.log(`  ✅ Report #${reportId} status updated to 'investigating'`);

        db.get('SELECT * FROM error_reports WHERE id = ?', [reportId], async (err, updatedReport) => {
          if (err || !updatedReport) {
            db.close();
            return;
          }

          await updateSlackMessageWithStatus(payload, updatedReport, '🔍 Under Investigation', userName, '', 'investigate_report');

          if (updatedReport.asana_task_id) {
            console.log(`  📋 Adding comment to Asana task`);
            await addAsanaComment(updatedReport.asana_task_id, `🔍 Investigation started by ${userName}`);
          }

          db.close();
          console.log(`  ✅ Investigation handler completed`);
        });
      });
    });
  } catch (error) {
    console.error('  ❌ Error in handleInvestigateReport:', error);
    db.close();
  }
}

async function handleResolveReport(reportId, location, userName, payload) {
  const db = getDatabase();
  
  try {
    console.log(`  ✅ Resolving report #${reportId}`);
    
    const updateQuery = `
      UPDATE error_reports 
      SET status = 'resolved',
          resolved_at = CURRENT_TIMESTAMP,
          updated_at = CURRENT_TIMESTAMP
      WHERE id = ?
    `;
    
    db.run(updateQuery, [reportId], function(err) {
      if (err) {
        console.error('  ❌ Database error:', err);
        db.close();
        return;
      }

      console.log(`  ✅ Report #${reportId} marked as resolved`);

      db.get('SELECT * FROM error_reports WHERE id = ?', [reportId], async (err, report) => {
        if (err || !report) {
          db.close();
          return;
        }

        await updateSlackMessageWithStatus(payload, report, '✅ Resolved - Status Locked', userName, 'This report can no longer be modified');

        if (report.asana_task_id) {
          console.log(`  📋 Marking Asana task as complete`);
          await updateAsanaTaskStatus(report.asana_task_id, 'resolved');
          await addAsanaComment(report.asana_task_id, `✅ Marked as resolved by ${userName}`);
        }

        db.close();
        console.log(`  ✅ Resolution handler completed`);
      });
    });
  } catch (error) {
    console.error('  ❌ Error in handleResolveReport:', error);
    db.close();
  }
}

async function updateSlackMessageWithStatus(payload, report, statusText, userName, additionalInfo = '', hideButtonActionId = null) {
  try {
    console.log(`  📤 Updating Slack message with status: ${statusText}`);

    const originalBlocks = payload.message.blocks;
    const originalActionsBlock = originalBlocks.find(block => block.type === 'actions');

    const updatedBlocks = [
      ...originalBlocks.filter(block => block.type !== 'context' && block.type !== 'actions'),
      {
        type: "section",
        text: {
          type: "mrkdwn",
          text: `*${statusText}* by ${userName}\n${additionalInfo}`
        }
      }
    ];

    if (originalActionsBlock && hideButtonActionId) {
      const filteredElements = originalActionsBlock.elements.filter(
        element => element.action_id !== hideButtonActionId
      );

      if (filteredElements.length > 0) {
        updatedBlocks.push({
          type: "actions",
          block_id: originalActionsBlock.block_id,
          elements: filteredElements
        });
      }
    }

    updatedBlocks.push({
      type: "context",
      elements: [{
        type: "mrkdwn",
        text: `Report ID: #${report.id} | Status: ${report.status} | Updated: ${new Date().toLocaleString()}`
      }]
    });

    const result = await updateSlackMessage(payload.message.ts, payload.channel.id, updatedBlocks, report.location);

    if (result.success) {
      console.log(`  ✅ Slack message updated successfully`);
    } else {
      console.error(`  ❌ Failed to update Slack message:`, result.error);
    }
  } catch (error) {
    console.error('  ❌ Error updating Slack message:', error);
  }
}

export default router;