# Start from ROS2 Humble (includes Ubuntu 22.04 + ROS2)
FROM ros:humble

# Install Node.js 20
RUN apt-get update && apt-get install -y \
    curl \
    && curl -fsSL https://deb.nodesource.com/setup_20.x | bash - \
    && apt-get install -y nodejs \
    && rm -rf /var/lib/apt/lists/*

# Verify installations
RUN node --version && npm --version

# Set working directory
WORKDIR /app

# Copy package files for frontend
COPY package*.json ./

# Install frontend dependencies
RUN npm install

# Copy backend package.json if it exists
# Create backend directory first
RUN mkdir -p backend

# Copy backend package files (use shell to handle if file doesn't exist)
RUN if [ -f ../backend/package.json ]; then \
      echo "Backend package.json found"; \
    else \
      echo "No backend package.json, skipping"; \
    fi

# Copy all application code (this includes backend/)
COPY . .

# Install backend dependencies if backend exists
RUN if [ -f backend/package.json ]; then \
      echo "Installing backend dependencies..." && \
      cd backend && npm install; \
    else \
      echo "No backend found, skipping backend install"; \
    fi

# Build frontend (creates dist/ folder)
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
EXPOSE 3001 5173

# Copy entrypoint script
COPY docker-entrypoint.sh /
RUN chmod +x /docker-entrypoint.sh

ENTRYPOINT ["/docker-entrypoint.sh"]