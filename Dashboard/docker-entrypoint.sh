#!/bin/bash
set -e

echo "🚀 Starting Dashboard container..."

# Source ROS2 environment
source /opt/ros/humble/setup.bash

# Set ROS_DOMAIN_ID to match unloader
export ROS_DOMAIN_ID=${ROS_DOMAIN_ID:-0}
echo "📡 ROS_DOMAIN_ID: $ROS_DOMAIN_ID"

# Check if backend exists and start it
if [ -d "/app/backend" ] && [ -f "/app/backend/server.js" ]; then
  echo "🔧 Starting backend..."
  cd /app/backend
  node server.js &
  BACKEND_PID=$!
  echo "✅ Backend started (PID: $BACKEND_PID)"
  
  # Wait for backend to be ready
  sleep 3
else
  echo "⚠️  No backend found, skipping..."
fi

# Verify dist folder exists
if [ ! -d "/app/dist" ]; then
  echo "❌ ERROR: /app/dist folder not found!"
  echo "Build may have failed. Contents of /app:"
  ls -la /app
  exit 1
fi

echo "✅ Found dist folder, starting frontend..."

# Start frontend with vite preview
echo "🎨 Starting frontend on port 5173..."
cd /app

# Use vite preview to serve the built files
npx vite preview --host 0.0.0.0 --port 5173 --strictPort &
FRONTEND_PID=$!
echo "✅ Frontend started (PID: $FRONTEND_PID)"

# Wait a moment for server to start
sleep 2

# Test if server is responding
if curl -s http://localhost:5173 > /dev/null; then
  echo "✅ Frontend is responding"
else
  echo "⚠️  Frontend may not be responding yet (this is sometimes OK)"
fi

echo "🎉 Dashboard is ready!"
echo "   Frontend: http://localhost:5173"
if [ -d "/app/backend" ]; then
  echo "   Backend:  http://localhost:3001"
fi

# Keep container running and forward signals
wait -n
exit $?