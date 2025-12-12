import axios from 'axios';

// use global SLACK_BOT_TOKEN for different locations
function getSlackBotToken() {
  return process.env.SLACK_BOT_TOKEN;
}

// webhook URL
function getSlackWebhookByLocation(location) {
  const webhookMap = {
    'location1': process.env.SLACK_WEBHOOK_URL_LOCATION1,
    'location2': process.env.SLACK_WEBHOOK_URL_LOCATION2,
    'location3': process.env.SLACK_WEBHOOK_URL_LOCATION3,
  };

  return webhookMap[location] || process.env.SLACK_WEBHOOK_URL;
}

// channel ID
function getSlackChannelByLocation(location) {
  const channelMap = {
    'location1': process.env.SLACK_CHANNEL_ID_LOCATION1,
    'location2': process.env.SLACK_CHANNEL_ID_LOCATION2,
    'location3': process.env.SLACK_CHANNEL_ID_LOCATION3,
  };

  return channelMap[location];
}

// Location name
function getLocationName(location) {
  const locationNames = {
    'location1': 'Boston Logan Airport',
    'location2': 'New York JFK Airport',
    'location3': 'Chicago O\'Hare Airport'
  };
  return locationNames[location] || location;
}

// use bot token to send message
//this is for sending messages with interactive components like buttons
//and for reply use message on livechat
export async function sendSlackMessageWithBot(message, location = 'location1', threadTs = null) {
  const botToken = getSlackBotToken();
  const channelId = getSlackChannelByLocation(location);

  if (!botToken || !channelId) {
    console.warn(`⚠️  Bot token or channel ID not configured for ${location}`);
    return { success: false, error: 'Bot token or channel ID not configured' };
  }

  try {
    const payload = {
      channel: channelId,
      text: message,
      ...(threadTs && { thread_ts: threadTs })
    };

    console.log(`📤 Sending message via Bot API to ${location} (${channelId})...`);

    const response = await axios.post('https://slack.com/api/chat.postMessage', payload, {
      headers: {
        'Authorization': `Bearer ${botToken}`,
        'Content-Type': 'application/json'
      },
      timeout: 10000
    });

    if (response.data.ok) {
      console.log(`✅ Bot message sent successfully to ${location}`);
      return { 
        success: true, 
        response: response.data,
        location,
        messageTs: response.data.ts 
      };
    } else {
      console.error('❌ Slack Bot API error:', response.data.error);
      return { success: false, error: response.data.error };
    }
  } catch (error) {
    console.error('❌ Error sending bot message:', error.message);
    return { success: false, error: error.message };
  }
}

// use webhook to send message
export async function sendSlackMessage(message, options = {}, location = 'location1') {
  const SLACK_WEBHOOK_URL = getSlackWebhookByLocation(location);
  
  if (!SLACK_WEBHOOK_URL) {
    console.warn(`⚠️  Slack webhook URL not configured for ${location}`);
    return { success: false, error: `Slack webhook URL not configured for ${location}` };
  }

  try {
    const payload = {
      text: message,
      ...options
    };

    console.log(`📤 Sending Slack message to ${location}...`);
    
    const response = await axios.post(SLACK_WEBHOOK_URL, payload, {
      headers: {
        'Content-Type': 'application/json'
      },
      timeout: 10000
    });

    if (response.status === 200) {
      console.log(`✅ Slack message sent successfully to ${location}`);
      return { success: true, response: response.data, location };
    } else {
      console.error('❌ Slack API returned non-200 status:', response.status);
      return { success: false, error: `HTTP ${response.status}` };
    }
  } catch (error) {
    console.error('❌ Error sending Slack message:', error.message);
    return { success: false, error: error.message };
  }
}

export async function sendChatMessageNotification(message, clientId, location = 'location1') {
  const locationName = getLocationName(location);

  const messageText = `*New Message From ${locationName}* 🗨️\n\n` +
    `*Message:* ${message}\n` +
    `*From:* Client ${clientId}\n` +
    `*Location:* ${locationName}\n` +
    `*Time:* ${new Date().toLocaleString()}`;

  const options = {
    blocks: [
      {
        type: "section",
        text: {
          type: "mrkdwn",
          text: messageText
        }
      },
      {
        type: "context",
        elements: [
          {
            type: "mrkdwn",
            text: `📍 *Location:* ${locationName} | 🆔 *Client:* ${clientId}`
          }
        ]
      }
    ]
  };

  return await sendSlackMessage(messageText, options, location);
}
//
export async function sendErrorReportNotification(report, location = 'location1', asanaTaskUrl = null) {
  const locationName = getLocationName(location);
  const channelId = getSlackChannelByLocation(location);
  const botToken = getSlackBotToken();

  const priorityEmoji = {
    'normal': '🟢',
    'urgent': '🔴'
  };

 
  const message = {
    channel: channelId,
    text: `${priorityEmoji[report.priority] || '📋'} New Error Report from ${locationName}: ${report.title}`,
    blocks: [
      {
        type: "header",
        text: {
          type: "plain_text",
          text: ` Error Report #${report.id}`,
          emoji: true
        }
      },
      {
        type: "section",
        fields: [
          {
            type: "mrkdwn",
            text: `*Title:*\n${report.title}`
          },
          {
            type: "mrkdwn",
            text: `*Location:*\n📍 ${locationName}`
          },
          {
            type: "mrkdwn",
            text: `*Category:*\n${report.category}`
          },
          {
            type: "mrkdwn",
            text: `*Priority:*\n${priorityEmoji[report.priority]} ${report.priority.toUpperCase()}`
          }
        ]
      },
      {
        type: "section",
        text: {
          type: "mrkdwn",
          text: `*Description:*\n${report.description}`
        }
      },
      {
        type: "section",
        fields: [
          {
            type: "mrkdwn",
            text: `*Email:*\n${report.email || 'Not provided'}`
          },
          {
            type: "mrkdwn",
            text: `*Submitted:*\n${new Date(report.created_at).toLocaleString()}`
          }
        ]
      },
      ...(asanaTaskUrl ? [{
        type: "section",
        text: {
          type: "mrkdwn",
          text: `📋 *Asana Task:* <${asanaTaskUrl}|View Task>`
        }
      }] : []),
      {
        type: "divider"
      },
      {
        type: "actions",
        block_id: `error_report_actions_${report.id}`,
        elements: [
          {
            type: "button",
            text: {
              type: "plain_text",
              text: " Start Investigation",
              emoji: true
            },
            style: "primary",
            value: JSON.stringify({ reportId: report.id, location: location, action: 'investigate' }),
            action_id: "investigate_report"
          },
          {
            type: "button",
            text: {
              type: "plain_text",
              text: "👤 Assign to Me",
              emoji: true
            },
            value: JSON.stringify({ reportId: report.id, location: location, action: 'assign' }),
            action_id: "assign_report"
          },
          {
            type: "button",
            text: {
              type: "plain_text",
              text: "Mark Resolved",
              emoji: true
            },
            style: "primary",
            value: JSON.stringify({ reportId: report.id, location: location, action: 'resolve' }),
            action_id: "resolve_report",
            confirm: {
              title: {
                type: "plain_text",
                text: "Confirm Resolution"
              },
              text: {
                type: "mrkdwn",
                text: "Are you sure this issue is resolved?"
              },
              confirm: {
                type: "plain_text",
                text: "Yes, Resolved"
              },
              deny: {
                type: "plain_text",
                text: "Cancel"
              }
            }
          }
        ]
      },
      {
        type: "context",
        elements: [
          {
            type: "mrkdwn",
            text: `Report ID: #${report.id} | Status: ${report.status || 'pending'}`
          }
        ]
      }
    ]
  };

  // send interactive message via Bot API if bot token is configured
  if (botToken && channelId) {
    try {
      console.log(`📤 Sending interactive error report to ${location} (${channelId})...`);
      
      const response = await axios.post('https://slack.com/api/chat.postMessage', message, {
        headers: {
          'Authorization': `Bearer ${botToken}`,
          'Content-Type': 'application/json'
        },
        timeout: 10000
      });

      if (response.data.ok) {
        console.log(`✅ Interactive error report sent successfully to ${location}`);
        return { 
          success: true, 
          response: response.data,
          location,
          messageTs: response.data.ts 
        };
      } else {
        console.error('❌ Slack Bot API error:', response.data.error);
        return { success: false, error: response.data.error };
      }
    } catch (error) {
      console.error('❌ Error sending interactive message:', error.message);
      return { success: false, error: error.message };
    }
  } else {
    // if not, fall back to simple webhook message
    console.warn('⚠️  Bot token not configured, falling back to webhook');
    const webhookUrl = getSlackWebhookByLocation(location);
    
    if (!webhookUrl) {
      return { success: false, error: 'No Slack configuration found' };
    }

    const simpleMessage = {
      text: `${priorityEmoji[report.priority]} New Error Report: ${report.title}`,
      blocks: message.blocks.filter(block => block.type !== 'actions') // remove action buttons
    };

    try {
      const response = await axios.post(webhookUrl, simpleMessage, {
        headers: { 'Content-Type': 'application/json' },
        timeout: 10000
      });

      return { success: response.status === 200, location };
    } catch (error) {
      console.error('❌ Error sending webhook message:', error.message);
      return { success: false, error: error.message };
    }
  }
}

export async function sendErrorReportStatusUpdate(report, location = 'location1') {
  const statusEmoji = {
    'pending': '⏳',
    'investigating': '🔍',
    'resolved': '✅',
    'closed': '❌'
  };

  const locationName = getLocationName(location);

  let message = `${statusEmoji[report.status] || '📋'} *Error Report Status Update*\n\n` +
    `*Title:* ${report.title}\n` +
    `*Status:* ${report.status.toUpperCase()}\n` +
    `*Location:* ${locationName}\n` +
    `*Updated:* ${new Date(report.updated_at).toLocaleString()}`;

  if (report.assigned_to) {
    message += `\n*Assigned to:* ${report.assigned_to}`;
  }

  return await sendSlackMessage(message, {}, location);
}

export async function updateSlackMessage(messageTs, channelId, newBlocks, location = 'location1') {
  const botToken = getSlackBotToken();
  
  if (!botToken || !messageTs || !channelId) {
    return { success: false, error: 'Missing required parameters' };
  }

  try {
    const response = await axios.post('https://slack.com/api/chat.update', {
      channel: channelId,
      ts: messageTs,
      blocks: newBlocks
    }, {
      headers: {
        'Authorization': `Bearer ${botToken}`,
        'Content-Type': 'application/json'
      },
      timeout: 10000
    });

    if (response.data.ok) {
      console.log(`✅ Slack message updated successfully`);
      return { success: true, response: response.data };
    } else {
      console.error('❌ Slack update error:', response.data.error);
      return { success: false, error: response.data.error };
    }
  } catch (error) {
    console.error('❌ Error updating Slack message:', error.message);
    return { success: false, error: error.message };
  }
}

export { getSlackBotToken, getSlackChannelByLocation };