//for this file, we are initializing the SQLite database, creating necessary tables, and inserting default settings.
//we use it for save: error reports, chat messages, dashboard data, and system settings.
// for clear up,use command: rm ./database.sqlite


import sqlite3 from 'sqlite3';
import { fileURLToPath } from 'url';
import { dirname, join } from 'path';
import { existsSync, mkdirSync } from 'fs';

const __filename = fileURLToPath(import.meta.url);
const __dirname = dirname(__filename);

const dbPath = process.env.DB_PATH || './database.sqlite';

export function initDatabase() {
  return new Promise((resolve, reject) => {
    const db = new sqlite3.Database(dbPath, (err) => {
      if (err) {
        console.error('Error opening database:', err);
        reject(err);
        return;
      }
      console.log('Connected to SQLite database');
    });

    // Create tables
    const createTables = `
      -- Error Reports Table
      CREATE TABLE IF NOT EXISTS error_reports (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        title TEXT NOT NULL,
        category TEXT NOT NULL,
        description TEXT NOT NULL,
        priority TEXT NOT NULL,
        email TEXT,
        location TEXT DEFAULT 'location1',
        status TEXT DEFAULT 'pending',
        attachments TEXT,
        created_at DATETIME DEFAULT CURRENT_TIMESTAMP,
        updated_at DATETIME DEFAULT CURRENT_TIMESTAMP,
        resolved_at DATETIME,
        assigned_to TEXT,
        slack_message_id TEXT,
        asana_task_id TEXT,
        asana_task_url TEXT
      );

      -- Chat Messages Table
      CREATE TABLE IF NOT EXISTS chat_messages (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        client_id TEXT NOT NULL,
        message TEXT NOT NULL,
        sender TEXT NOT NULL,
        location TEXT DEFAULT 'location1',
        timestamp DATETIME DEFAULT CURRENT_TIMESTAMP,
        slack_message_id TEXT,
        is_sent_to_slack BOOLEAN DEFAULT 0
      );

      -- Dashboard Data Table (for future robot integration)
      CREATE TABLE IF NOT EXISTS dashboard_data (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        robot_id TEXT,
        status TEXT,
        battery_level INTEGER,
        current_task TEXT,
        location TEXT DEFAULT 'location1',
        last_activity DATETIME DEFAULT CURRENT_TIMESTAMP,
        data JSON,
        created_at DATETIME DEFAULT CURRENT_TIMESTAMP
      );

      -- System Settings Table
      CREATE TABLE IF NOT EXISTS system_settings (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        key TEXT UNIQUE NOT NULL,
        value TEXT,
        description TEXT,
        updated_at DATETIME DEFAULT CURRENT_TIMESTAMP
      );

      -- Create indexes for better performance
      CREATE INDEX IF NOT EXISTS idx_error_reports_status ON error_reports(status);
      CREATE INDEX IF NOT EXISTS idx_error_reports_location ON error_reports(location);
      CREATE INDEX IF NOT EXISTS idx_error_reports_created_at ON error_reports(created_at);
      CREATE INDEX IF NOT EXISTS idx_error_reports_asana_task ON error_reports(asana_task_id);
      CREATE INDEX IF NOT EXISTS idx_chat_messages_timestamp ON chat_messages(timestamp);
      CREATE INDEX IF NOT EXISTS idx_chat_messages_location ON chat_messages(location);
      CREATE INDEX IF NOT EXISTS idx_dashboard_data_robot_id ON dashboard_data(robot_id);
      CREATE INDEX IF NOT EXISTS idx_dashboard_data_location ON dashboard_data(location);
    `;

    db.exec(createTables, (err) => {
      if (err) {
        console.error('Error creating tables:', err);
        reject(err);
        return;
      }
      console.log('✅ Database tables created successfully');
      
      // Insert default settings
      const defaultSettings = [
        {
          key: 'slack_webhook_url_location1',
          value: process.env.SLACK_WEBHOOK_URL_LOCATION1 || '',
          description: 'Slack webhook URL for Location 1 (Boston)'
        },
        {
          key: 'slack_webhook_url_location2',
          value: process.env.SLACK_WEBHOOK_URL_LOCATION2 || '',
          description: 'Slack webhook URL for Location 2 (New York)'
        },
        {
          key: 'slack_webhook_url_location3',
          value: process.env.SLACK_WEBHOOK_URL_LOCATION3 || '',
          description: 'Slack webhook URL for Location 3 (Chicago)'
        },
        {
          key: 'max_file_size',
          value: '10485760',
          description: 'Maximum file upload size in bytes'
        },
        {
          key: 'allowed_file_types',
          value: 'png,jpg,jpeg,pdf,txt,log',
          description: 'Allowed file types for uploads'
        }
      ];

      const insertSettings = db.prepare(`
        INSERT OR REPLACE INTO system_settings (key, value, description)
        VALUES (?, ?, ?)
      `);

      defaultSettings.forEach(setting => {
        insertSettings.run(setting.key, setting.value, setting.description);
      });

      insertSettings.finalize();
      
      // Create uploads directory if it doesn't exist
      const uploadsDir = join(__dirname, '..', 'uploads');
      if (!existsSync(uploadsDir)) {
        mkdirSync(uploadsDir, { recursive: true });
        console.log('✅ Created uploads directory');
      }

      db.close((err) => {
        if (err) {
          console.error('Error closing database:', err);
          reject(err);
          return;
        }
        console.log('✅ Database initialization completed');
        resolve();
      });
    });
  });
}

export function getDatabase() {
  return new sqlite3.Database(dbPath);
}