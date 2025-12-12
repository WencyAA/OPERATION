// routes/users.js
// usermange - compy

import express from 'express';
import bcrypt from 'bcryptjs';
import jwt from 'jsonwebtoken';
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

const dbAll = (db, sql, params = []) => {
  return new Promise((resolve, reject) => {
    db.all(sql, params, (err, rows) => {
      if (err) reject(err);
      else resolve(rows);
    });
  });
};

// verify the admin
const verifyAdmin = async (req, res, next) => {
  const authHeader = req.headers.authorization;
  
  if (!authHeader || !authHeader.startsWith('Bearer ')) {
    return res.status(401).json({ error: 'Unauthorized' });
  }

  try {
    const token = authHeader.split(' ')[1];
    const decoded = jwt.verify(token, process.env.JWT_SECRET);
    
    if (!['super_admin', 'company_admin'].includes(decoded.role)) {
      return res.status(403).json({ error: 'Admin access required' });
    }
    
    req.user = decoded;
    next();
  } catch (error) {
    res.status(401).json({ error: 'Invalid token' });
  }
};

router.use(verifyAdmin);

// ============================================
// GET /api/users - get user list
// ============================================
router.get('/', async (req, res) => {
  const db = getDatabase();
  const { companyId } = req.query;
  
  try {
    let users;
    
    if (req.user.role === 'super_admin') {
      // super admin can check all companies's list
      if (companyId) {
        users = await dbAll(db, `
          SELECT u.id, u.username, u.display_name, u.email, u.role, u.is_active, 
                 u.mfa_enabled, u.last_login, u.created_at, u.company_id,
                 c.name as company_name, c.code as company_code
          FROM users u
          JOIN companies c ON u.company_id = c.id
          WHERE u.company_id = ?
          ORDER BY u.role, u.username
        `, [companyId]);
      } else {
        users = await dbAll(db, `
          SELECT u.id, u.username, u.display_name, u.email, u.role, u.is_active, 
                 u.mfa_enabled, u.last_login, u.created_at, u.company_id,
                 c.name as company_name, c.code as company_code
          FROM users u
          JOIN companies c ON u.company_id = c.id
          ORDER BY c.name, u.role, u.username
        `);
      }
    } else {
      // the company 's amin can check there own staff
      users = await dbAll(db, `
        SELECT u.id, u.username, u.display_name, u.email, u.role, u.is_active, 
               u.mfa_enabled, u.last_login, u.created_at, u.company_id,
               c.name as company_name, c.code as company_code
        FROM users u
        JOIN companies c ON u.company_id = c.id
        WHERE u.company_id = ?
        ORDER BY u.role, u.username
      `, [req.user.companyId]);
    }

    db.close();
    res.json({ users });

  } catch (error) {
    db.close();
    console.error('Get users error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// POST /api/users - create
// ============================================
router.post('/', async (req, res) => {
  const { username, password, displayName, email, role, companyId } = req.body;
  
  if (!username || !password) {
    return res.status(400).json({ error: 'Username and password are required' });
  }

  // verify
  const allowedRoles = ['company_admin', 'operator'];
  if (req.user.role === 'super_admin') {
    allowedRoles.push('super_admin');
  }
  
  const userRole = role || 'operator';
  if (!allowedRoles.includes(userRole)) {
    return res.status(400).json({ error: `Invalid role. Allowed: ${allowedRoles.join(', ')}` });
  }

  // sure which company
  let targetCompanyId;
  if (req.user.role === 'super_admin') {
    targetCompanyId = companyId || req.user.companyId;
  } else {
    
    targetCompanyId = req.user.companyId;
    
    
    if (userRole === 'super_admin') {
      return res.status(403).json({ error: 'Cannot create super admin' });
    }
  }

  if (!targetCompanyId) {
    return res.status(400).json({ error: 'Company ID is required' });
  }

  const db = getDatabase();
  
  try {
   
    const company = await dbGet(db, 'SELECT id FROM companies WHERE id = ?', [targetCompanyId]);
    if (!company) {
      db.close();
      return res.status(400).json({ error: 'Company not found' });
    }

    
    const existing = await dbGet(db, 
      'SELECT id FROM users WHERE username = ? AND company_id = ?', 
      [username, targetCompanyId]
    );
    
    if (existing) {
      db.close();
      return res.status(400).json({ error: 'Username already exists in this company' });
    }

   
    const passwordHash = await bcrypt.hash(password, 12);

    
    const result = await dbRun(db, `
      INSERT INTO users (company_id, username, password_hash, display_name, email, role)
      VALUES (?, ?, ?, ?, ?, ?)
    `, [targetCompanyId, username, passwordHash, displayName || username, email || null, userRole]);

    db.close();
    res.status(201).json({
      success: true,
      userId: result.lastID,
      message: 'User created successfully. User must set up MFA on first login.'
    });

  } catch (error) {
    db.close();
    console.error('Create user error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// PUT /api/users/:id - update
// ============================================
router.put('/:id', async (req, res) => {
  const userId = parseInt(req.params.id);
  const { displayName, email, role, isActive, password } = req.body;

  const db = getDatabase();
  
  try {
    // get user
    const user = await dbGet(db, 'SELECT * FROM users WHERE id = ?', [userId]);
    
    if (!user) {
      db.close();
      return res.status(404).json({ error: 'User not found' });
    }

    // check
    if (req.user.role === 'company_admin') {
     
      if (user.company_id !== req.user.companyId) {
        db.close();
        return res.status(403).json({ error: 'Cannot modify users from other companies' });
      }
   
      if (user.role === 'super_admin') {
        db.close();
        return res.status(403).json({ error: 'Cannot modify super admin' });
      }
     
      if (role === 'super_admin') {
        db.close();
        return res.status(403).json({ error: 'Cannot assign super admin role' });
      }
    }

   
    if (userId === req.user.userId && isActive === false) {
      db.close();
      return res.status(400).json({ error: 'Cannot deactivate yourself' });
    }

    
    let updateFields = [];
    let params = [];

    if (displayName !== undefined) {
      updateFields.push('display_name = ?');
      params.push(displayName);
    }
    if (email !== undefined) {
      updateFields.push('email = ?');
      params.push(email);
    }
    if (role !== undefined && ['company_admin', 'operator'].includes(role)) {
      updateFields.push('role = ?');
      params.push(role);
    }
    if (isActive !== undefined) {
      updateFields.push('is_active = ?');
      params.push(isActive ? 1 : 0);
    }
    if (password) {
      const passwordHash = await bcrypt.hash(password, 12);
      updateFields.push('password_hash = ?');
      params.push(passwordHash);
    }

    if (updateFields.length === 0) {
      db.close();
      return res.status(400).json({ error: 'No fields to update' });
    }

    updateFields.push('updated_at = CURRENT_TIMESTAMP');
    params.push(userId);

    await dbRun(db, `UPDATE users SET ${updateFields.join(', ')} WHERE id = ?`, params);

    db.close();
    res.json({ success: true, message: 'User updated successfully' });

  } catch (error) {
    db.close();
    console.error('Update user error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// DELETE /api/users/:id - delete
// ============================================
router.delete('/:id', async (req, res) => {
  const userId = parseInt(req.params.id);
  const db = getDatabase();
  
  try {
    const user = await dbGet(db, 'SELECT * FROM users WHERE id = ?', [userId]);
    
    if (!user) {
      db.close();
      return res.status(404).json({ error: 'User not found' });
    }

   
    if (userId === req.user.userId) {
      db.close();
      return res.status(400).json({ error: 'Cannot delete yourself' });
    }

   
    if (req.user.role === 'company_admin') {
      if (user.company_id !== req.user.companyId) {
        db.close();
        return res.status(403).json({ error: 'Cannot delete users from other companies' });
      }
      if (user.role === 'super_admin') {
        db.close();
        return res.status(403).json({ error: 'Cannot delete super admin' });
      }
    }

    await dbRun(db, 'DELETE FROM users WHERE id = ?', [userId]);

    db.close();
    res.json({ success: true, message: 'User deleted successfully' });

  } catch (error) {
    db.close();
    console.error('Delete user error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// POST /api/users/:id/reset-mfa 
// ============================================
router.post('/:id/reset-mfa', async (req, res) => {
  const userId = parseInt(req.params.id);
  const db = getDatabase();
  
  try {
    const user = await dbGet(db, 'SELECT * FROM users WHERE id = ?', [userId]);
    
    if (!user) {
      db.close();
      return res.status(404).json({ error: 'User not found' });
    }

  
    if (req.user.role === 'company_admin') {
      if (user.company_id !== req.user.companyId) {
        db.close();
        return res.status(403).json({ error: 'Cannot reset MFA for users from other companies' });
      }
      if (user.role === 'super_admin') {
        db.close();
        return res.status(403).json({ error: 'Cannot reset MFA for super admin' });
      }
    }

    await dbRun(db, `
      UPDATE users SET 
        totp_secret = NULL, 
        totp_temp_secret = NULL, 
        mfa_enabled = 0, 
        updated_at = CURRENT_TIMESTAMP 
      WHERE id = ?
    `, [userId]);

    db.close();
    res.json({ success: true, message: 'MFA reset successfully. User must set up MFA on next login.' });

  } catch (error) {
    db.close();
    console.error('Reset MFA error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// POST /api/users/:id/reset-password 
// ============================================
router.post('/:id/reset-password', async (req, res) => {
  const userId = parseInt(req.params.id);
  const { newPassword } = req.body;
  
  if (!newPassword || newPassword.length < 6) {
    return res.status(400).json({ error: 'Password must be at least 6 characters' });
  }

  const db = getDatabase();
  
  try {
    const user = await dbGet(db, 'SELECT * FROM users WHERE id = ?', [userId]);
    
    if (!user) {
      db.close();
      return res.status(404).json({ error: 'User not found' });
    }

 
    if (req.user.role === 'company_admin') {
      if (user.company_id !== req.user.companyId) {
        db.close();
        return res.status(403).json({ error: 'Cannot reset password for users from other companies' });
      }
      if (user.role === 'super_admin') {
        db.close();
        return res.status(403).json({ error: 'Cannot reset password for super admin' });
      }
    }

    const passwordHash = await bcrypt.hash(newPassword, 12);
    
    await dbRun(db, `
      UPDATE users SET 
        password_hash = ?, 
        updated_at = CURRENT_TIMESTAMP 
      WHERE id = ?
    `, [passwordHash, userId]);

    db.close();
    res.json({ success: true, message: 'Password reset successfully' });

  } catch (error) {
    db.close();
    console.error('Reset password error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

export default router;