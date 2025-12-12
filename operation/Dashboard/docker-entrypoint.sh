#!/bin/bash
set -e

echo "🚀 Starting Dashboard container..."

# Source ROS2 environment
source /opt/ros/humble/setup.bash

# Set ROS_DOMAIN_ID
export ROS_DOMAIN_ID=${ROS_DOMAIN_ID:-0}
echo "📡 ROS_DOMAIN_ID: $ROS_DOMAIN_ID"

# Start rosbridge_server
echo "🌉 Starting ROS Bridge Server on port 9090..."
ros2 launch rosbridge_server rosbridge_websocket_launch.xml &
ROSBRIDGE_PID=$!
echo "✅ ROS Bridge started (PID: $ROSBRIDGE_PID)"

# Wait for rosbridge to be ready
sleep 3

# Check if backend exists and start it
if [ -d "/app/backend" ] && [ -f "/app/backend/server.js" ]; then
  echo "🔧 Starting backend..."
  cd /app/backend
  node server.js &
  BACKEND_PID=$!
  echo "✅ Backend started (PID: $BACKEND_PID)"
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
npx vite preview --host 0.0.0.0 --port 5173 --strictPort &
FRONTEND_PID=$!
echo "✅ Frontend started (PID: $FRONTEND_PID)"

sleep 2

# Test servers
if curl -s http://localhost:5173 > /dev/null; then
  echo "✅ Frontend is responding"
else
  echo "⚠️  Frontend may not be responding yet"
fi

if curl -s http://localhost:9090 > /dev/null 2>&1; then
  echo "✅ ROS Bridge is responding on port 9090"
else
  echo "⚠️  ROS Bridge may not be responding yet (waiting for startup...)"
fi

if [ -d "/app/backend" ]; then
  if curl -s http://localhost:3001/api/health > /dev/null 2>&1; then
    echo "✅ Backend is responding"
  else
    echo "⚠️  Backend may not be responding yet"
  fi
fi

echo ""
echo "🎉 Dashboard is ready!"
echo "   Frontend:   http://localhost:5173"
echo "   ROS Bridge: ws://localhost:9090"
if [ -d "/app/backend" ]; then
  echo "   Backend:    http://localhost:3001"
fi
echo ""

# Keep container running and forward signals
wait -n
exit $?