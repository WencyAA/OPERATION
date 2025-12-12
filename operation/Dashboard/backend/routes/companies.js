// routes/companies.js
// company create user

import express from 'express';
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

// verify the super admin 
const verifySuperAdmin = async (req, res, next) => {
  const authHeader = req.headers.authorization;
  
  if (!authHeader || !authHeader.startsWith('Bearer ')) {
    return res.status(401).json({ error: 'Unauthorized' });
  }

  try {
    const token = authHeader.split(' ')[1];
    const decoded = jwt.verify(token, process.env.JWT_SECRET);
    
    if (decoded.role !== 'super_admin') {
      return res.status(403).json({ error: 'Super admin access required' });
    }
    
    req.user = decoded;
    next();
  } catch (error) {
    res.status(401).json({ error: 'Invalid token' });
  }
};


router.use(verifySuperAdmin);

// ============================================
// GET /api/companies - get list
// ============================================
router.get('/', async (req, res) => {
  const db = getDatabase();
  
  try {
    const companies = await dbAll(db, `
      SELECT c.*, 
             COUNT(DISTINCT u.id) as user_count,
             COUNT(DISTINCT CASE WHEN u.role = 'company_admin' THEN u.id END) as admin_count
      FROM companies c
      LEFT JOIN users u ON c.id = u.company_id AND u.is_active = 1
      GROUP BY c.id
      ORDER BY c.created_at DESC
    `);
    
    db.close();
    res.json({ companies });
    
  } catch (error) {
    db.close();
    console.error('Get companies error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// GET /api/companies/:id - get single company
// ============================================
router.get('/:id', async (req, res) => {
  const db = getDatabase();
  
  try {
    const company = await dbGet(db, 'SELECT * FROM companies WHERE id = ?', [req.params.id]);
    
    if (!company) {
      db.close();
      return res.status(404).json({ error: 'Company not found' });
    }
    
    const users = await dbAll(db, `
      SELECT id, username, display_name, email, role, is_active, mfa_enabled, last_login, created_at
      FROM users 
      WHERE company_id = ?
      ORDER BY role, username
    `, [req.params.id]);
    
    db.close();
    res.json({ company, users });
    
  } catch (error) {
    db.close();
    console.error('Get company error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// POST /api/companies - create
// ============================================
router.post('/', async (req, res) => {
  const { name, code, contactEmail, contactPhone, address } = req.body;
  
  if (!name || !code) {
    return res.status(400).json({ error: 'Company name and code are required' });
  }

  const companyCode = code.toUpperCase().replace(/[^A-Z0-9]/g, '');
  
  if (companyCode.length < 2 || companyCode.length > 20) {
    return res.status(400).json({ error: 'Company code must be 2-20 alphanumeric characters' });
  }

  const db = getDatabase();
  
  try {
    
    const existing = await dbGet(db, 'SELECT id FROM companies WHERE code = ?', [companyCode]);
    
    if (existing) {
      db.close();
      return res.status(400).json({ error: 'Company code already exists' });
    }

    const result = await dbRun(db, `
      INSERT INTO companies (name, code, contact_email, contact_phone, address)
      VALUES (?, ?, ?, ?, ?)
    `, [name, companyCode, contactEmail || null, contactPhone || null, address || null]);

    db.close();
    res.status(201).json({
      success: true,
      companyId: result.lastID,
      companyCode,
      message: 'Company created successfully'
    });

  } catch (error) {
    db.close();
    console.error('Create company error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// PUT /api/companies/:id - update
// ============================================
router.put('/:id', async (req, res) => {
  const { name, contactEmail, contactPhone, address, isActive } = req.body;
  const companyId = req.params.id;

  const db = getDatabase();
  
  try {
    const company = await dbGet(db, 'SELECT * FROM companies WHERE id = ?', [companyId]);
    
    if (!company) {
      db.close();
      return res.status(404).json({ error: 'Company not found' });
    }

    await dbRun(db, `
      UPDATE companies SET
        name = COALESCE(?, name),
        contact_email = COALESCE(?, contact_email),
        contact_phone = COALESCE(?, contact_phone),
        address = COALESCE(?, address),
        is_active = COALESCE(?, is_active),
        updated_at = CURRENT_TIMESTAMP
      WHERE id = ?
    `, [name, contactEmail, contactPhone, address, isActive, companyId]);

    db.close();
    res.json({ success: true, message: 'Company updated successfully' });

  } catch (error) {
    db.close();
    console.error('Update company error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// ============================================
// DELETE /api/companies/:id - delete
// ============================================
router.delete('/:id', async (req, res) => {
  const companyId = req.params.id;
  const db = getDatabase();
  
  try {
    
    const company = await dbGet(db, 'SELECT * FROM companies WHERE id = ?', [companyId]);
    
    if (!company) {
      db.close();
      return res.status(404).json({ error: 'Company not found' });
    }

   
    if (company.code === (process.env.DEV_COMPANY_CODE || 'INTUITIVEMOTION')) {
      db.close();
      return res.status(403).json({ error: 'Cannot delete developer company' });
    }

    
    await dbRun(db, 'DELETE FROM users WHERE company_id = ?', [companyId]);

    await dbRun(db, 'DELETE FROM companies WHERE id = ?', [companyId]);

    db.close();
    res.json({ success: true, message: 'Company and all its users deleted successfully' });

  } catch (error) {
    db.close();
    console.error('Delete company error:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

export default router;