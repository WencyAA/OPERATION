// routes/slack-events.js
// save use slack events and interactive components
//when on slack setting, the request url for event should have ending like: /api/slack/events
//    https://system-visibility-caroline-optimization.trycloudflare.com/api/slack/events 
//when on slack setting, the request url for interactive should have ending like: /api/slack/interactive
//    https://system-visibility-caroline-optimization.trycloudflare.com/api/slack/interactive

// routes/slack-events.js
// it is used to handle slack events and interactive components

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
    console.warn(' Missing Slack signature headers or signing secret');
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

  // respond to event callbacks
  if (type === 'event_callback' && event) {
    res.sendStatus(200);

    // ingore bot messages
    if (event.bot_id || event.subtype === 'bot_message') {
      console.log('⏭️  Ignoring bot message');
      return;
    }

    // handle message events
    if (event.type === 'message' && event.text) {
      console.log('     Message from Slack:', event.text);
      console.log('   Channel:', event.channel);
      console.log('   User:', event.user);

      try {
        // locate message location based on channel ID
        const channelToLocation = {
          [process.env.SLACK_CHANNEL_ID_LOCATION1]: 'location1',
          [process.env.SLACK_CHANNEL_ID_LOCATION2]: 'location2',
          [process.env.SLACK_CHANNEL_ID_LOCATION3]: 'location3',
        };

        const location = channelToLocation[event.channel] || 'location1';
        console.log(`📍 Message is from ${location}`);

        // save message to database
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

          // broadcast to all connected WebSocket clients
          const wss = req.app.locals.wss;
          if (wss && wss.clients) {
            const broadcastData = {
              type: 'message',
              message: event.text,
              text: event.text,
              sender: 'bot',
              clientId: supportClientId,
              location: location,
              timestamp: new Date().toISOString(),
              from: 'slack',
              id: messageId
            };

            let clientCount = 0;
            wss.clients.forEach(client => {
              if (client.readyState === 1) {
                try {
                  client.send(JSON.stringify(broadcastData));
                  clientCount++;
                } catch (sendError) {
                  console.error('Error sending to WebSocket client:', sendError);
                }
              }
            });

            console.log(`📤 Broadcast sent to ${clientCount} WebSocket clients`);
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
    
    // immediate response to Slack
    res.status(200).send();
    
    // payload 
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
    
    // button action handling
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

      // different action handlers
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
    console.error('Error stack:', error.stack);
  }
});


//this is for status investigate
// it is an change status to investigating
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

      //if done or closed, cannot change
      if (report.status === 'resolved' || report.status === 'closed') {
        console.log(`  ⚠️  Report is ${report.status}, cannot change status`);
        
        await updateSlackMessageWithStatus(
          payload,
          report,
          '⚠️ Cannot Change Status',
          userName,
          `This report is already ${report.status.toUpperCase()}`
        );
        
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

          // 
          await updateSlackMessageWithStatus(payload, updatedReport, '🔍 Under Investigation', userName, '', 'investigate_report');

      //add comment to asana,make sure asana task id exists
          if (updatedReport.asana_task_id) {
            console.log(`  📋 Adding comment to Asana task`);
            await addAsanaComment(
              updatedReport.asana_task_id,
              `🔍 Investigation started by ${userName}`
            );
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


async function handleAssignReport(reportId, location, userName, payload) {
  const db = getDatabase();
  
  try {
    console.log(`  📝 Assigning report #${reportId} to ${userName}`);
    
   
    db.get('SELECT * FROM error_reports WHERE id = ?', [reportId], async (err, report) => {
      if (err || !report) {
        console.error('  ❌ Error fetching report:', err);
        db.close();
        return;
      }

     
      if (report.status === 'resolved' || report.status === 'closed') {
        console.log(`  ⚠️  Report is ${report.status}, cannot assign`);
        
        await updateSlackMessageWithStatus(
          payload,
          report,
          '⚠️ Cannot Assign',
          userName,
          `This report is already ${report.status.toUpperCase()}`
        );
        
        db.close();
        return;
      }

      // assign to user
      const updateQuery = `
        UPDATE error_reports 
        SET assigned_to = ?,
            updated_at = CURRENT_TIMESTAMP
        WHERE id = ?
      `;
      
      db.run(updateQuery, [userName, reportId], function(err) {
        if (err) {
          console.error('  ❌ Database error:', err);
          db.close();
          return;
        }

        console.log(`  ✅ Report #${reportId} assigned to ${userName}`);

        db.get('SELECT * FROM error_reports WHERE id = ?', [reportId], async (err, updatedReport) => {
          if (err || !updatedReport) {
            db.close();
            return;
          }

    
          await updateSlackMessageWithStatus(payload, updatedReport, '👤 Assigned', userName, '', 'assign_report');

          // add asana comment
          if (updatedReport.asana_task_id) {
            await addAsanaComment(
              updatedReport.asana_task_id,
              `👤 Assigned to ${userName}`
            );
          }

          db.close();
          console.log(`  ✅ Assignment handler completed`);
        });
      });
    });
  } catch (error) {
    console.error('  ❌ Error in handleAssignReport:', error);
    db.close();
  }
}


//create asana task handler
//it can be deleted if not needed
async function handleCreateAsanaTask(reportId, location, userName, payload) {
  const db = getDatabase();
  
  try {
    console.log(`  📋 Creating Asana task for report #${reportId}`);
    
    db.get('SELECT * FROM error_reports WHERE id = ?', [reportId], async (err, report) => {
      if (err || !report) {
        console.error('  ❌ Error fetching report:', err);
        db.close();
        return;
      }

      if (report.asana_task_id) {
        console.log(`  ⚠️  Asana task already exists: ${report.asana_task_id}`);
        await updateSlackMessageWithStatus(
          payload, 
          report, 
          '📋 Asana Task Already Exists', 
          userName,
          `<${report.asana_task_url}|View Task in Asana>`
        );
        db.close();
        return;
      }

      
      console.log(`  📤 Creating Asana task...`);
      const asanaResult = await createAsanaTask(report, location);

      if (asanaResult.success) {
        console.log(`  ✅ Asana task created: ${asanaResult.taskId}`);
        
        
        const updateQuery = `
          UPDATE error_reports 
          SET asana_task_id = ?,
              asana_task_url = ?,
              updated_at = CURRENT_TIMESTAMP
          WHERE id = ?
        `;
        
        db.run(updateQuery, [asanaResult.taskId, asanaResult.taskUrl, reportId], async (err) => {
          if (err) {
            console.error('  ❌ Error saving Asana task ID:', err);
          }

          
          const channelId = getSlackChannelByLocation(location);
          if (channelId) {
            console.log(`  📤 Sharing Asana task to Slack channel...`);
            await sendSlackMessageWithBot(
              `📋 *Asana Task Created for Report #${reportId}*\n\n` +
              `Task: [${report.priority.toUpperCase()}] ${report.title}\n` +
              `View in Asana: ${asanaResult.taskUrl}\n` +
              `Created by: ${userName}`,
              location
            );
          }

          
          await updateSlackMessageWithStatus(
            payload, 
            report, 
            '📋 Asana Task Created', 
            userName,
            `<${asanaResult.taskUrl}|View Task in Asana>`
          );

          db.close();
          console.log(`  ✅ Asana creation handler completed`);
        });
      } else {
        console.error('  ❌ Failed to create Asana task:', asanaResult.error);
        
        await updateSlackMessageWithStatus(
          payload, 
          report, 
          '❌ Asana Task Creation Failed', 
          userName,
          `Error: ${asanaResult.error}`
        );
        
        db.close();
      }
    });
  } catch (error) {
    console.error('  ❌ Error in handleCreateAsanaTask:', error);
    db.close();
  }
}

//done status handler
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

       
        await updateSlackMessageWithStatus(
          payload, 
          report, 
          '✅ Resolved - Status Locked', 
          userName,
          'This report can no longer be modified'
        );

        if (report.asana_task_id) {
          console.log(`  📋 Marking Asana task as complete`);
          await updateAsanaTaskStatus(report.asana_task_id, 'resolved');
          await addAsanaComment(
            report.asana_task_id,
            `✅ Marked as resolved by ${userName}`
          );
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

    // Find the original actions block
    const originalActionsBlock = originalBlocks.find(block => block.type === 'actions');

    // Build updated blocks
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

    // If we should keep action buttons (excluding specific button)
    if (originalActionsBlock && hideButtonActionId) {
      const filteredElements = originalActionsBlock.elements.filter(
        element => element.action_id !== hideButtonActionId
      );

      // Only add actions block if there are remaining buttons
      if (filteredElements.length > 0) {
        updatedBlocks.push({
          type: "actions",
          block_id: originalActionsBlock.block_id,
          elements: filteredElements
        });
      }
    }

    // Add context block at the end
    updatedBlocks.push({
      type: "context",
      elements: [
        {
          type: "mrkdwn",
          text: `Report ID: #${report.id} | Status: ${report.status} | Updated: ${new Date().toLocaleString()}`
        }
      ]
    });

    const result = await updateSlackMessage(
      payload.message.ts,
      payload.channel.id,
      updatedBlocks,
      report.location
    );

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