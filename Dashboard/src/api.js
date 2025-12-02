// src/api.js

/**
 * API Configuration
 * Automatically switches between development and production URLs
 */

const isDevelopment = import.meta.env.MODE === 'development';

export const API_CONFIG = {
  BASE_URL: isDevelopment 
    ? 'http://localhost:3001'  // ✅ Changed back to 3001 for local development
    : (import.meta.env.VITE_API_URL || 'https://operators.intuitivemotion.ai'),
  
  WS_URL: isDevelopment 
    ? 'ws://localhost:3001'  // ✅ Changed back to 3001 for local development
    : (import.meta.env.VITE_WS_URL || 'wss://operators.intuitivemotion.ai'),
  
  TIMEOUT: 30000,
};

console.log('🔧 API Config loaded:', {
  mode: import.meta.env.MODE,
  isDevelopment,
  BASE_URL: API_CONFIG.BASE_URL,
  WS_URL: API_CONFIG.WS_URL
});

// Export API endpoints
export const API_ENDPOINTS = {
  // Health check
  HEALTH: `${API_CONFIG.BASE_URL}/api/health`,
  
  // Chat endpoints
  CHAT_MESSAGES: `${API_CONFIG.BASE_URL}/api/chat/messages`,
  
  // Error report endpoints
  ERROR_REPORTS: `${API_CONFIG.BASE_URL}/api/error-reports`,
  
  // Dashboard endpoints
  DASHBOARD_STATS: `${API_CONFIG.BASE_URL}/api/dashboard/stats`,
  DASHBOARD_REPORTS: `${API_CONFIG.BASE_URL}/api/dashboard/reports`,
  
  // Slack endpoints
  SLACK_EVENTS: `${API_CONFIG.BASE_URL}/api/slack/events`,
  SLACK_INTERACTIVE: `${API_CONFIG.BASE_URL}/api/slack/interactive`,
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
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), API_CONFIG.TIMEOUT);
    
    const response = await fetch(endpoint, {
      ...options,
      signal: controller.signal,
      headers: {
        'Content-Type': 'application/json',
        ...options.headers,
      },
    });

    clearTimeout(timeout);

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