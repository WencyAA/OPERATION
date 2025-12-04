# Start from ROS2 Humble (includes Ubuntu 22.04 + ROS2)
FROM ros:humble

# Install Node.js 20 and rosbridge
RUN apt-get update && apt-get install -y \
    curl \
    ros-humble-rosbridge-suite \
    && curl -fsSL https://deb.nodesource.com/setup_20.x | bash - \
    && apt-get install -y nodejs \
    && rm -rf /var/lib/apt/lists/*

# Verify installations (source ROS first for ros2 command)
RUN node --version && npm --version
RUN bash -c "source /opt/ros/humble/setup.bash && ros2 pkg list | grep rosbridge"

# Set working directory
WORKDIR /app

# Copy package files for frontend
COPY package*.json ./

# Install frontend dependencies
RUN npm install

# Create backend directory
RUN mkdir -p backend

# Copy backend package.json first (if it exists)
COPY backend/package*.json ./backend/ 2>/dev/null || :

# Install backend dependencies if backend exists
RUN if [ -f backend/package.json ]; then \
      echo "Installing backend dependencies..." && \
      cd backend && npm install; \
    else \
      echo "No backend found, skipping backend install"; \
    fi

# Copy all application code
COPY . .

# Build frontend
RUN npm run build

# Verify build output
RUN ls -la /app && \
    if [ -d dist ]; then \
      echo "✅ Build successful - dist/ folder created" && \
      ls -la dist/; \
    else \
      echo "❌ Build failed - no dist/ folder" && \
      exit 1; \
    fi

# Expose ports
EXPOSE 3001 5173 9090

# Copy entrypoint script
COPY docker-entrypoint.sh /
RUN chmod +x /docker-entrypoint.sh

ENTRYPOINT ["/docker-entrypoint.sh"]