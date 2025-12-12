// database/migrations/001_multi_tenant_users.js
// mutiple company and role

import sqlite3 from 'sqlite3';
import bcrypt from 'bcryptjs';
import dotenv from 'dotenv';

dotenv.config();

const dbPath = process.env.DB_PATH || './database.sqlite';

async function migrate() {
  return new Promise((resolve, reject) => {
    const db = new sqlite3.Database(dbPath, (err) => {
      if (err) {
        console.error('Error opening database:', err);
        reject(err);
        return;
      }
      console.log('Connected to SQLite database for migration');
    });

    const createTables = `
      -- ============================================
      -- Company
      -- ============================================
      CREATE TABLE IF NOT EXISTS companies (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        name TEXT NOT NULL,
        code TEXT UNIQUE NOT NULL,
        contact_email TEXT,
        contact_phone TEXT,
        address TEXT,
        is_active BOOLEAN DEFAULT 1,
        created_at DATETIME DEFAULT CURRENT_TIMESTAMP,
        updated_at DATETIME DEFAULT CURRENT_TIMESTAMP
      );

      -- ============================================
      -- User
      -- ============================================
      CREATE TABLE IF NOT EXISTS users (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        company_id INTEGER,
        username TEXT NOT NULL,
        password_hash TEXT NOT NULL,
        display_name TEXT,
        email TEXT,
        role TEXT NOT NULL DEFAULT 'operator',
        totp_secret TEXT,
        totp_temp_secret TEXT,
        mfa_enabled BOOLEAN DEFAULT 0,
        is_active BOOLEAN DEFAULT 1,
        last_login DATETIME,
        created_at DATETIME DEFAULT CURRENT_TIMESTAMP,
        updated_at DATETIME DEFAULT CURRENT_TIMESTAMP,
        FOREIGN KEY (company_id) REFERENCES companies(id),
        UNIQUE(company_id, username)
      );

      -- ============================================
      -- Role :
      -- super_admin: 你公司的超级管理员，可以管理所有公司和用户
      -- company_admin: 客户公司的管理员，只能管理自己公司的用户
      -- operator: 客户公司的操作员，只能操作机器人
      -- ============================================

      -- Indexes
      CREATE INDEX IF NOT EXISTS idx_companies_code ON companies(code);
      CREATE INDEX IF NOT EXISTS idx_companies_is_active ON companies(is_active);
      CREATE INDEX IF NOT EXISTS idx_users_company_id ON users(company_id);
      CREATE INDEX IF NOT EXISTS idx_users_username ON users(username);
      CREATE INDEX IF NOT EXISTS idx_users_role ON users(role);
      CREATE INDEX IF NOT EXISTS idx_users_is_active ON users(is_active);
    `;

    db.exec(createTables, async (err) => {
      if (err) {
        console.error('Error creating tables:', err);
        reject(err);
        return;
      }

      console.log('✅ Tables created successfully');

      try {
        // create your company
        const devCompanyName = process.env.DEV_COMPANY_NAME || 'IntuitiveMotion';
        const devCompanyCode = process.env.DEV_COMPANY_CODE || 'INTUITIVEMOTION';
        
        await new Promise((resolve, reject) => {
          db.run(
            `INSERT OR IGNORE INTO companies (name, code, contact_email) VALUES (?, ?, ?)`,
            [devCompanyName, devCompanyCode, process.env.DEV_COMPANY_EMAIL || 'admin@intuitivemotion.com'],
            function(err) {
              if (err) reject(err);
              else resolve(this.lastID);
            }
          );
        });
        console.log(`✅ Developer company created: ${devCompanyName}`);

        // get ID
        const company = await new Promise((resolve, reject) => {
          db.get('SELECT id FROM companies WHERE code = ?', [devCompanyCode], (err, row) => {
            if (err) reject(err);
            else resolve(row);
          });
        });

        // create super admin
        const superAdminUsername = process.env.SUPER_ADMIN_USERNAME || 'superadmin';
        const superAdminPassword = process.env.SUPER_ADMIN_PASSWORD || 'admin123';
        const passwordHash = await bcrypt.hash(superAdminPassword, 12);

        await new Promise((resolve, reject) => {
          db.run(
            `INSERT OR IGNORE INTO users (company_id, username, password_hash, display_name, role) 
             VALUES (?, ?, ?, ?, ?)`,
            [company.id, superAdminUsername, passwordHash, 'Super Administrator', 'super_admin'],
            function(err) {
              if (err) reject(err);
              else resolve(this.lastID);
            }
          );
        });

        console.log(`\n✅ Super admin created:`);
        console.log(`   Username: ${superAdminUsername}`);
        console.log(`   Password: ${superAdminPassword}`);
        console.log(`   ⚠️  Please change this password after first login!\n`);

        db.close((err) => {
          if (err) {
            console.error('Error closing database:', err);
            reject(err);
            return;
          }
          console.log('✅ Migration completed successfully');
          resolve();
        });

      } catch (hashError) {
        console.error('Error during setup:', hashError);
        db.close();
        reject(hashError);
      }
    });
  });
}

migrate()
  .then(() => process.exit(0))
  .catch((err) => {
    console.error('Migration failed:', err);
    process.exit(1);
  });