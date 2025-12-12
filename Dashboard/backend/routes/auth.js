// routes/auth.js
// login、MFA、Token

import express from 'express';
import bcrypt from 'bcryptjs';
import jwt from 'jsonwebtoken';
import speakeasy from 'speakeasy';
import QRCode from 'qrcode';
import { getDatabase } from '../database/init.js';

const router = express.Router();

// ============================================
// Helper Functions
// ============================================
const dbRun = (db, sql, params = []) => {
  return new Promise((resolve, reject) => {
    db.run(sql, params, function(err) {
      if (err) reject(err);
      else resolve({ lastID: this.lastID, changes: this.changes });
    });
  });
};

const dbGet = (db, sql, params = []) => {
  return new Promise((resolve, reject) => {
    db.get(sql, params, (err, row) => {
      if (err) reject(err);
      else resolve(row);
    });
  });
};

// ============================================
// POST /api/auth/login - Step 1: verify the password
// ============================================
router.post('/login', async (req, res) => {
    console.log('🔐 ==========================================');
    console.log('🔐 LOGIN REQUEST RECEIVED');
    console.log('  Username:', req.body.username);
    console.log('  Has Password:', !!req.body.password);
    console.log('  Company Code:', req.body.companyCode || 'NONE (Super Admin)');
    console.log('🔐 ==========================================');
    
    const { username, password, companyCode } = req.body;
    
    if (!username || !password) {
      console.log('❌ Missing credentials');
      return res.status(400).json({ error: 'Username and password are required' });
    }
  
    const db = getDatabase();
    
    try {
      let user;
      
      if (companyCode) {
        console.log('👤 Looking for regular user with company code...');
        const company = await dbGet(db, 
          'SELECT id, is_active FROM companies WHERE code = ?', 
          [companyCode.toUpperCase()]
        );
        
        if (!company) {
          console.log('❌ Company not found');
          db.close();
          return res.status(401).json({ error: 'Invalid company code' });
        }
        
        if (!company.is_active) {
          console.log('❌ Company is disabled');
          db.close();
          return res.status(403).json({ error: 'This company account has been disabled' });
        }
        
        user = await dbGet(db, 
          `SELECT u.*, c.name as company_name, c.code as company_code 
           FROM users u 
           JOIN companies c ON u.company_id = c.id 
           WHERE u.username = ? AND u.company_id = ? AND u.is_active = 1`,
          [username, company.id]
        );
      } else {
        console.log('👑 Looking for super admin...');
        user = await dbGet(db,
          `SELECT u.*, c.name as company_name, c.code as company_code 
           FROM users u 
           JOIN companies c ON u.company_id = c.id 
           WHERE u.username = ? AND u.role = 'super_admin' AND u.is_active = 1`,
          [username]
        );
      }
  
      if (!user) {
        console.log('❌ User not found in database');
        db.close();
        return res.status(401).json({ error: 'Invalid username or password' });
      }
  
      console.log('✅ User found:', user.username, '- Role:', user.role);
  
      const isValidPassword = await bcrypt.compare(password, user.password_hash);
      
      if (!isValidPassword) {
        console.log('❌ Invalid password');
        db.close();
        return res.status(401).json({ error: 'Invalid username or password' });
      }
  
      console.log('✅ Password correct');
      db.close();
  
      if (!user.totp_secret) {
        console.log('🔐 MFA not set up - sending setup token');
        return res.status(200).json({
          requiresMfaSetup: true,
          tempToken: jwt.sign(
            { userId: user.id, step: 'mfa_setup' },
            process.env.JWT_SECRET,
            { expiresIn: '10m' }
          ),
          message: 'MFA setup required'
        });
      }
  
      console.log('🔐 MFA already set up - sending verify token');
      res.json({
        requiresMfa: true,
        tempToken: jwt.sign(
          { userId: user.id, step: 'mfa_verify' },
          process.env.JWT_SECRET,
          { expiresIn: '5m' }
        ),
        message: 'Please enter your MFA code'
      });
  
    } catch (error) {
      db.close();
      console.error('❌ Login error:', error);
      res.status(500).json({ error: 'Internal server error' });
    }
  });

// ============================================
// POST /api/auth/setup-mfa - TOTP QRcode
// ============================================
router.post('/setup-mfa', async (req, res) => {
  const { tempToken } = req.body;

  if (!tempToken) {
    return res.status(400).json({ error: 'Temporary token is required' });
  }

  try {
    const decoded = jwt.verify(tempToken, process.env.JWT_SECRET);
    
    if (decoded.step !== 'mfa_setup') {
      return res.status(400).json({ error: 'Invalid token for MFA setup' });
    }

    const db = getDatabase();
    const user = await dbGet(db, 
      `SELECT u.*, c.name as company_name 
       FROM users u 
       JOIN companies c ON u.company_id = c.id 
       WHERE u.id = ?`, 
      [decoded.userId]
    );
    
    if (!user) {
      db.close();
      return res.status(404).json({ error: 'User not found' });
    }

   
    const secret = speakeasy.generateSecret({
      name: `Intuitive Motion (${user.company_name}):${user.username}`,
      issuer: 'intuitivemotion',
      length: 20
    });


    await dbRun(db, 
      'UPDATE users SET totp_temp_secret = ?, updated_at = CURRENT_TIMESTAMP WHERE id = ?',
      [secret.base32, user.id]
    );

    const qrCodeUrl = await QRCode.toDataURL(secret.otpauth_url);

    db.close();
    res.json({
      secret: secret.base32,
      qrCode: qrCodeUrl,
      message: 'Scan QR code with your authenticator app'
    });

  } catch (error) {
    if (error.name === 'JsonWebTokenError' || error.name === 'TokenExpiredError') {
      return res.status(401).json({ error: 'Invalid or expired token' });
    }
    console.error('MFA setup error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// POST /api/auth/verify-mfa-setup - 
// ============================================
router.post('/verify-mfa-setup', async (req, res) => {
  const { tempToken, code } = req.body;

  if (!tempToken || !code) {
    return res.status(400).json({ error: 'Token and verification code are required' });
  }

  try {
    const decoded = jwt.verify(tempToken, process.env.JWT_SECRET);
    
    if (decoded.step !== 'mfa_setup') {
      return res.status(400).json({ error: 'Invalid token' });
    }

    const db = getDatabase();
    const user = await dbGet(db, 
      `SELECT u.*, c.name as company_name, c.code as company_code 
       FROM users u 
       JOIN companies c ON u.company_id = c.id 
       WHERE u.id = ?`, 
      [decoded.userId]
    );
    
    if (!user || !user.totp_temp_secret) {
      db.close();
      return res.status(400).json({ error: 'MFA setup not initiated' });
    }

    //  TOTP
    const isValid = speakeasy.totp.verify({
      secret: user.totp_temp_secret,
      encoding: 'base32',
      token: code,
      window: 1
    });

    if (!isValid) {
      db.close();
      return res.status(401).json({ error: 'Invalid verification code' });
    }

    // keep
    await dbRun(db,
      `UPDATE users SET 
       totp_secret = totp_temp_secret, 
       totp_temp_secret = NULL, 
       mfa_enabled = 1, 
       updated_at = CURRENT_TIMESTAMP 
       WHERE id = ?`,
      [user.id]
    );

    // JWT
    const authToken = jwt.sign(
      { 
        userId: user.id, 
        username: user.username,
        companyId: user.company_id,
        companyCode: user.company_code,
        role: user.role 
      },
      process.env.JWT_SECRET,
      { expiresIn: process.env.JWT_EXPIRES_IN || '8h' }
    );

    db.close();
    res.json({
      success: true,
      token: authToken,
      user: {
        id: user.id,
        username: user.username,
        displayName: user.display_name,
        email: user.email,
        role: user.role,
        companyId: user.company_id,
        companyName: user.company_name,
        companyCode: user.company_code
      }
    });

  } catch (error) {
    if (error.name === 'JsonWebTokenError' || error.name === 'TokenExpiredError') {
      return res.status(401).json({ error: 'Invalid or expired token' });
    }
    console.error('MFA verification error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// POST /api/auth/verify-mfa - login verify MFA
// ============================================
router.post('/verify-mfa', async (req, res) => {
  const { tempToken, code } = req.body;

  if (!tempToken || !code) {
    return res.status(400).json({ error: 'Token and MFA code are required' });
  }

  try {
    const decoded = jwt.verify(tempToken, process.env.JWT_SECRET);
    
    if (decoded.step !== 'mfa_verify') {
      return res.status(400).json({ error: 'Invalid token' });
    }

    const db = getDatabase();
    const user = await dbGet(db, 
      `SELECT u.*, c.name as company_name, c.code as company_code 
       FROM users u 
       JOIN companies c ON u.company_id = c.id 
       WHERE u.id = ? AND u.is_active = 1`, 
      [decoded.userId]
    );
    
    if (!user || !user.totp_secret) {
      db.close();
      return res.status(400).json({ error: 'MFA not configured' });
    }

    // get TOTP
    const isValid = speakeasy.totp.verify({
      secret: user.totp_secret,
      encoding: 'base32',
      token: code,
      window: 1
    });

    if (!isValid) {
      db.close();
      return res.status(401).json({ error: 'Invalid MFA code' });
    }

    // update
    await dbRun(db,
      'UPDATE users SET last_login = CURRENT_TIMESTAMP WHERE id = ?',
      [user.id]
    );

    // JWT
    const authToken = jwt.sign(
      { 
        userId: user.id, 
        username: user.username,
        companyId: user.company_id,
        companyCode: user.company_code,
        role: user.role 
      },
      process.env.JWT_SECRET,
      { expiresIn: process.env.JWT_EXPIRES_IN || '8h' }
    );

    db.close();
    res.json({
      success: true,
      token: authToken,
      user: {
        id: user.id,
        username: user.username,
        displayName: user.display_name,
        email: user.email,
        role: user.role,
        companyId: user.company_id,
        companyName: user.company_name,
        companyCode: user.company_code
      }
    });

  } catch (error) {
    if (error.name === 'JsonWebTokenError' || error.name === 'TokenExpiredError') {
      return res.status(401).json({ error: 'Invalid or expired token' });
    }
    console.error('MFA verification error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// POST /api/auth/verify - berify Token
// ============================================
router.post('/verify', async (req, res) => {
  const authHeader = req.headers.authorization;
  
  if (!authHeader || !authHeader.startsWith('Bearer ')) {
    return res.status(401).json({ valid: false, error: 'No token provided' });
  }

  const token = authHeader.split(' ')[1];

  try {
    const decoded = jwt.verify(token, process.env.JWT_SECRET);
    
    const db = getDatabase();
    const user = await dbGet(db, 
      `SELECT u.id, u.username, u.display_name, u.email, u.role, u.company_id,
              c.name as company_name, c.code as company_code
       FROM users u 
       JOIN companies c ON u.company_id = c.id 
       WHERE u.id = ? AND u.is_active = 1 AND c.is_active = 1`, 
      [decoded.userId]
    );
    db.close();

    if (!user) {
      return res.status(401).json({ valid: false, error: 'User not found or inactive' });
    }

    res.json({
      valid: true,
      user: {
        id: user.id,
        username: user.username,
        displayName: user.display_name,
        email: user.email,
        role: user.role,
        companyId: user.company_id,
        companyName: user.company_name,
        companyCode: user.company_code
      }
    });

  } catch (error) {
    res.status(401).json({ valid: false, error: 'Invalid token' });
  }
});

// ============================================
// POST /api/auth/logout
// ============================================
router.post('/logout', (req, res) => {
  res.json({ success: true, message: 'Logged out successfully' });
});

export default router;