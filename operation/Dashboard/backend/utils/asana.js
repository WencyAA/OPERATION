
import axios from 'axios';

function getAsanaConfig() {
  return {
    token: process.env.ASANA_ACCESS_TOKEN,
    workspace: process.env.ASANA_WORKSPACE_ID,
    projectId: process.env.ASANA_PROJECT_ID
  };
}

function getAsanaProjectByLocation(location) {
  const projectMap = {
    'location1': process.env.ASANA_PROJECT_ID_LOCATION1,
    'location2': process.env.ASANA_PROJECT_ID_LOCATION2,
    'location3': process.env.ASANA_PROJECT_ID_LOCATION3,
  };
  return projectMap[location] || process.env.ASANA_PROJECT_ID;
}

function getLocationName(location) {
  const locationNames = {
    'location1': 'Boston Logan Airport',
    'location2': 'New York JFK Airport',
    'location3': 'Chicago O\'Hare Airport'
  };
  return locationNames[location] || location;
}

/**
 * Get custom field GIDs from environment variables
 */
function getCustomFieldGids() {
  return {
    reportId: process.env.ASANA_CUSTOM_FIELD_REPORT_ID,
    location: process.env.ASANA_CUSTOM_FIELD_LOCATION,
    category: process.env.ASANA_CUSTOM_FIELD_CATEGORY,
    email: process.env.ASANA_CUSTOM_FIELD_EMAIL,
    status: process.env.ASANA_CUSTOM_FIELD_STATUS
  };
}

/**
 * Build custom fields object for Asana task
 */
function buildCustomFields(report, location) {
  const customFieldGids = getCustomFieldGids();
  const customFields = {};
  const locationName = getLocationName(location);

  // Only add custom fields if GIDs are configured
  if (customFieldGids.reportId) {
    customFields[customFieldGids.reportId] = report.id.toString();
  }

  if (customFieldGids.location) {
    customFields[customFieldGids.location] = locationName;
  }

  if (customFieldGids.category) {
    customFields[customFieldGids.category] = report.category;
  }

  if (customFieldGids.email && report.email) {
    customFields[customFieldGids.email] = report.email;
  }

  if (customFieldGids.status) {
    customFields[customFieldGids.status] = report.status || 'pending';
  }

  return Object.keys(customFields).length > 0 ? customFields : null;
}
 
export async function createAsanaTask(report, location = 'location1') {
  const config = getAsanaConfig();

  if (!config.token) {
    console.warn('⚠️  Asana access token not configured');
    return { success: false, error: 'Asana not configured' };
  }

  try {
    const projectId = getAsanaProjectByLocation(location);
    const locationName = getLocationName(location);

    const priorityMap = {
        'urgent': 'High',
        'normal': 'Medium'
      };

    const taskDescription = `
Error Report Details:
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
📋 Report ID: #${report.id}
📍 Location: ${locationName}
📧 Reported by: ${report.email || 'Anonymous'}
📅 Created: ${new Date(report.created_at).toLocaleString()}
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
🔖 Category: ${report.category}
⚠️  Priority: ${report.priority.toUpperCase()}
📝 Description:
${report.description}
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

    `.trim();

    // Build custom fields
    const customFields = buildCustomFields(report, location);

    const taskData = {
      data: {
        name: `[${report.priority.toUpperCase()}] ${report.title}`,
        notes: taskDescription,
        projects: projectId ? [projectId] : undefined,
        workspace: config.workspace,
        priority: priorityMap[report.priority] || 'Medium',
        due_on: report.priority === 'critical' ?
          new Date(Date.now() + 24 * 60 * 60 * 1000).toISOString().split('T')[0] :
          new Date(Date.now() + 7 * 24 * 60 * 60 * 1000).toISOString().split('T')[0],
        // Add custom fields if configured
        ...(customFields && { custom_fields: customFields })
      }
    };

    console.log(`📤 Creating Asana task for report #${report.id}...`);
    if (customFields) {
      console.log(`   ✨ Populating ${Object.keys(customFields).length} custom fields`);
    }

    const response = await axios.post(
      'https://app.asana.com/api/1.0/tasks',
      taskData,
      {
        headers: {
          'Authorization': `Bearer ${config.token}`,
          'Content-Type': 'application/json'
        },
        timeout: 10000
      }
    );

    if (response.data && response.data.data) {
      const task = response.data.data;
      console.log(`✅ Asana task created successfully: ${task.gid}`);

      return {
        success: true,
        taskId: task.gid,
        taskUrl: task.permalink_url || `https://app.asana.com/0/${projectId}/${task.gid}`,
        task: task
      };
    } else {
      throw new Error('Invalid response from Asana API');
    }

  } catch (error) {
    console.error('❌ Error creating Asana task:', error.message);
    if (error.response) {
      console.error('Asana API error details:', error.response.data);
    }
    return {
      success: false,
      error: error.message,
      details: error.response?.data
    };
  }
}

export async function updateAsanaTaskStatus(taskId, status) {
  const config = getAsanaConfig();
  
  if (!config.token || !taskId) {
    return { success: false, error: 'Missing configuration or task ID' };
  }

  try {
    const statusMap = {
      'pending': { completed: false },
      'investigating': { completed: false },
      'resolved': { completed: true },
      'closed': { completed: true }
    };

    const updateData = {
      data: statusMap[status] || { completed: false }
    };

    const response = await axios.put(
      `https://app.asana.com/api/1.0/tasks/${taskId}`,
      updateData,
      {
        headers: {
          'Authorization': `Bearer ${config.token}`,
          'Content-Type': 'application/json'
        }
      }
    );

    console.log(`✅ Asana task ${taskId} updated to status: ${status}`);
    return { success: true, task: response.data.data };

  } catch (error) {
    console.error('❌ Error updating Asana task:', error.message);
    return { success: false, error: error.message };
  }
}

export async function addAsanaComment(taskId, comment) {
  const config = getAsanaConfig();

  if (!config.token || !taskId) {
    return { success: false, error: 'Missing configuration or task ID' };
  }

  try {
    const response = await axios.post(
      `https://app.asana.com/api/1.0/tasks/${taskId}/stories`,
      {
        data: {
          text: comment
        }
      },
      {
        headers: {
          'Authorization': `Bearer ${config.token}`,
          'Content-Type': 'application/json'
        }
      }
    );

    console.log(`✅ Comment added to Asana task ${taskId}`);
    return { success: true, story: response.data.data };

  } catch (error) {
    console.error('❌ Error adding Asana comment:', error.message);
    return { success: false, error: error.message };
  }
}

//Fetch custom fields available in an Asana project, This helps you find the GIDs needed for auto-filling fields

export async function getProjectCustomFields(location = 'location1') {
  const config = getAsanaConfig();

  if (!config.token) {
    return { success: false, error: 'Asana not configured' };
  }

  try {
    const projectId = getAsanaProjectByLocation(location);

    if (!projectId) {
      return { success: false, error: 'Project ID not configured for this location' };
    }

    console.log(`📋 Fetching custom fields for project ${projectId}...`);

    const response = await axios.get(
      `https://app.asana.com/api/1.0/projects/${projectId}`,
      {
        params: {
          opt_fields: 'custom_fields,custom_fields.name,custom_fields.type,custom_fields.enum_options,custom_fields.enum_options.name'
        },
        headers: {
          'Authorization': `Bearer ${config.token}`,
          'Content-Type': 'application/json'
        },
        timeout: 10000
      }
    );

    if (response.data && response.data.data) {
      const customFields = response.data.data.custom_fields || [];

      console.log(`✅ Found ${customFields.length} custom fields`);

      return {
        success: true,
        customFields: customFields.map(field => ({
          gid: field.gid,
          name: field.name,
          type: field.type,
          enumOptions: field.enum_options?.map(opt => ({
            gid: opt.gid,
            name: opt.name
          }))
        })),
        projectId: projectId,
        location: location
      };
    } else {
      throw new Error('Invalid response from Asana API');
    }

  } catch (error) {
    console.error('❌ Error fetching custom fields:', error.message);
    if (error.response) {
      console.error('Asana API error details:', error.response.data);
    }
    return {
      success: false,
      error: error.message,
      details: error.response?.data
    };
  }
}