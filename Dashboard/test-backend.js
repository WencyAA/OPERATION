#!/usr/bin/env node

// Simple test script to verify backend functionality
import fetch from 'node-fetch';

const BASE_URL = 'http://localhost:3001';

async function testEndpoint(endpoint, method = 'GET', body = null) {
  try {
    const options = {
      method,
      headers: {
        'Content-Type': 'application/json',
      },
    };

    if (body) {
      options.body = JSON.stringify(body);
    }

    const response = await fetch(`${BASE_URL}${endpoint}`, options);
    const data = await response.json();

    console.log(`✅ ${method} ${endpoint} - Status: ${response.status}`);
    return { success: true, data, status: response.status };
  } catch (error) {
    console.log(`❌ ${method} ${endpoint} - Error: ${error.message}`);
    return { success: false, error: error.message };
  }
}

async function runTests() {
  console.log('🧪 Testing Robot Management System Backend\n');

  // Test health check
  console.log('1. Testing Health Check...');
  await testEndpoint('/api/health');

  // Test error reports
  console.log('\n2. Testing Error Reports...');
  
  // Get initial reports
  await testEndpoint('/api/error-reports');
  
  // Create a test report
  const testReport = {
    title: 'Test Robot Issue',
    category: 'robot',
    description: 'This is a test error report for system verification',
    priority: 'medium',
    email: 'test@example.com'
  };
  
  const createResult = await testEndpoint('/api/error-reports', 'POST', testReport);
  
  if (createResult.success && createResult.data.id) {
    const reportId = createResult.data.id;
    
    // Test getting specific report
    await testEndpoint(`/api/error-reports/${reportId}`);
    
    // Test status update
    await testEndpoint(`/api/error-reports/${reportId}/status`, 'PUT', {
      status: 'investigating',
      assigned_to: 'Test Admin'
    });
  }

  // Test chat functionality
  console.log('\n3. Testing Chat System...');
  
  const testMessage = {
    message: 'Test chat message from automated test',
    clientId: 'test-client-123',
    sender: 'user'
  };
  
  await testEndpoint('/api/chat/messages', 'POST', testMessage);
  await testEndpoint('/api/chat/messages?limit=10');
  await testEndpoint('/api/chat/clients');

  // Test dashboard
  console.log('\n4. Testing Dashboard...');
  await testEndpoint('/api/dashboard/overview');
  await testEndpoint('/api/dashboard/recent-activity');
  await testEndpoint('/api/dashboard/system-health');

  // Test statistics
  console.log('\n5. Testing Statistics...');
  await testEndpoint('/api/error-reports/stats');
  await testEndpoint('/api/chat/stats');

  console.log('\n🎉 Backend testing completed!');
  console.log('\n📝 Note: Check the Slack webhook URL in your .env file to receive notifications.');
  console.log('🔗 WebSocket connection test requires a browser or WebSocket client.');
}

// Check if fetch is available (Node.js 18+)
if (typeof fetch === 'undefined') {
  console.log('❌ This script requires Node.js 18+ or node-fetch package');
  console.log('💡 Install node-fetch: npm install node-fetch');
  process.exit(1);
}

runTests().catch(console.error);