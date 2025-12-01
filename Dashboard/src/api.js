// src/api.js

/**
 * API Configuration
 * Automatically switches between development and production URLs
 */

const isDevelopment = import.meta.env.MODE === 'development';

export const API_CONFIG = {
  BASE_URL: isDevelopment 
    ? 'http://localhost:5000'  // ✅ Changed from 3001 to 5000
    : (import.meta.env.VITE_API_URL || 'https://operators.intuitivemotion.ai'),
  
  WS_URL: isDevelopment 
    ? 'ws://localhost:5000'  // ✅ Changed from 3001 to 5000
    : (import.meta.env.VITE_WS_URL || 'wss://operators.intuitivemotion.ai')
};

console.log('🔧 API Config loaded:', {
  mode: import.meta.env.MODE,
  isDevelopment,
  BASE_URL: API_CONFIG.BASE_URL,
  WS_URL: API_CONFIG.WS_URL
});

// Export API endpoints
export const API_ENDPOINTS = {
  // Chat endpoints
  CHAT_MESSAGES: `${API_CONFIG.BASE_URL}/api/chat/messages`,
  
  // Error report endpoints
  ERROR_REPORTS: `${API_CONFIG.BASE_URL}/api/error-reports`,
  
  // Dashboard endpoints
  DASHBOARD: `${API_CONFIG.BASE_URL}/api/dashboard`,
  
  // Slack endpoints
  SLACK_EVENTS: `${API_CONFIG.BASE_URL}/api/slack/events`,
  SLACK_INTERACTIVE: `${API_CONFIG.BASE_URL}/api/slack/interactive`,
  
  // Health check
  HEALTH: `${API_CONFIG.BASE_URL}/api/health`,
};

// Helper function to build URLs with query parameters
export const buildUrl = (endpoint, params = {}) => {
  const url = new URL(endpoint);
  Object.keys(params).forEach(key => {
    if (params[key] !== undefined && params[key] !== null) {
      url.searchParams.append(key, params[key]);
    }
  });
  return url.toString();
};

// Helper function for API requests with error handling
export const apiRequest = async (endpoint, options = {}) => {
  try {
    const response = await fetch(endpoint, {
      ...options,
      headers: {
        'Content-Type': 'application/json',
        ...options.headers,
      },
    });

    if (!response.ok) {
      const errorData = await response.json().catch(() => ({}));
      throw new Error(errorData.error || `HTTP error! status: ${response.status}`);
    }

    return await response.json();
  } catch (error) {
    console.error('API Request failed:', error);
    throw error;
  }
};

export default API_CONFIG;