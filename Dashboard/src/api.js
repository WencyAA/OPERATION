// src/api.js

const isDevelopment = import.meta.env.MODE === 'development';

export const API_CONFIG = {
  BASE_URL: isDevelopment 
    ? 'http://localhost:3002'
    : (import.meta.env.VITE_API_URL || 'https://operators.intuitivemotion.ai'),
  
  // WebSocket URL - using /ws endpoint
  WS_URL: isDevelopment 
    ? 'ws://localhost:3002/ws'
    : (import.meta.env.VITE_WS_URL || 'wss://operators.intuitivemotion.ai/ws'),
  
  TIMEOUT: 30000,
};

console.log('🔧 API Config loaded:', {
  mode: import.meta.env.MODE,
  isDevelopment,
  BASE_URL: API_CONFIG.BASE_URL,
  WS_URL: API_CONFIG.WS_URL
});

export const API_ENDPOINTS = {
  HEALTH: `${API_CONFIG.BASE_URL}/api/health`,
  CHAT_MESSAGES: `${API_CONFIG.BASE_URL}/api/chat/messages`,
  ERROR_REPORTS: `${API_CONFIG.BASE_URL}/api/error-reports`,
  DASHBOARD_STATS: `${API_CONFIG.BASE_URL}/api/dashboard/stats`,
  DASHBOARD_REPORTS: `${API_CONFIG.BASE_URL}/api/dashboard/reports`,
  SLACK_EVENTS: `${API_CONFIG.BASE_URL}/api/slack/events`,
  SLACK_INTERACTIVE: `${API_CONFIG.BASE_URL}/api/slack/interactive`,
};

export const buildUrl = (endpoint, params = {}) => {
  const url = new URL(endpoint);
  Object.keys(params).forEach(key => {
    if (params[key] !== undefined && params[key] !== null) {
      url.searchParams.append(key, params[key]);
    }
  });
  return url.toString();
};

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