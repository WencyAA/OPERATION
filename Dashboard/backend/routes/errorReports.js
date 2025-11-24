import express from 'express';
import multer from 'multer';
import path from 'path';
import { fileURLToPath } from 'url';
import { dirname, join } from 'path';
import { v4 as uuidv4 } from 'uuid';
import Joi from 'joi';
import { getDatabase } from '../database/init.js';
import { sendErrorReportNotification, sendErrorReportStatusUpdate } from '../utils/slack.js';
import { createAsanaTask, getProjectCustomFields } from '../utils/asana.js';

const __filename = fileURLToPath(import.meta.url);
const __dirname = dirname(__filename);

const router = express.Router();

// Configure multer for file uploads
const storage = multer.diskStorage({
  destination: (req, file, cb) => {
    const uploadsDir = join(__dirname, '..', 'uploads');
    cb(null, uploadsDir);
  },
  filename: (req, file, cb) => {
    const uniqueName = `${uuidv4()}-${file.originalname}`;
    cb(null, uniqueName);
  }
});

const upload = multer({
  storage: storage,
  limits: {
    fileSize: 10 * 1024 * 1024 // 10MB limit
  },
  fileFilter: (req, file, cb) => {
    const allowedTypes = /jpeg|jpg|png|pdf|txt|log/;
    const extname = allowedTypes.test(path.extname(file.originalname).toLowerCase());
    const mimetype = allowedTypes.test(file.mimetype);

    if (mimetype && extname) {
      return cb(null, true);
    } else {
      cb(new Error('Invalid file type. Only images, PDFs, and text files are allowed.'));
    }
  }
});

// Validation schemas
const errorReportSchema = Joi.object({
  title: Joi.string().min(5).max(200).required(),
  category: Joi.string().valid('robot', 'drawer', 'software', 'hardware', 'network', 'other').required(),
  description: Joi.string().min(10).max(2000).required(),
  priority: Joi.string().valid('normal', 'urgent').required(),
  email: Joi.string().email().optional().allow(''),
  location: Joi.string().valid('location1', 'location2', 'location3').optional().default('location1')
});

const statusUpdateSchema = Joi.object({
  status: Joi.string().valid('pending', 'investigating', 'resolved', 'closed').required(),
  assigned_to: Joi.string().optional().allow('')
});

// GET /api/error-reports - Get all error reports
router.get('/', async (req, res) => {
  try {
    const db = getDatabase();
    const { status, location, limit = 50, offset = 0 } = req.query;

    let query = 'SELECT * FROM error_reports';
    const params = [];
    const conditions = [];

    if (status) {
      conditions.push('status = ?');
      params.push(status);
    }

    if (location) {
      conditions.push('location = ?');
      params.push(location);
    }

    if (conditions.length > 0) {
      query += ' WHERE ' + conditions.join(' AND ');
    }

    query += ' ORDER BY created_at DESC LIMIT ? OFFSET ?';
    params.push(parseInt(limit), parseInt(offset));

    db.all(query, params, (err, rows) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch error reports' });
      }

      // Parse attachments JSON for each report
      const reports = rows.map(report => ({
        ...report,
        attachments: report.attachments ? JSON.parse(report.attachments) : []
      }));

      db.close();
      res.json({ reports, total: rows.length });
    });
  } catch (error) {
    console.error('Error fetching reports:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/error-reports/:id - Get specific error report
router.get('/:id', async (req, res) => {
  try {
    const db = getDatabase();
    const { id } = req.params;

    db.get('SELECT * FROM error_reports WHERE id = ?', [id], (err, row) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch error report' });
      }

      if (!row) {
        db.close();
        return res.status(404).json({ error: 'Error report not found' });
      }

      // Parse attachments JSON
      const report = {
        ...row,
        attachments: row.attachments ? JSON.parse(row.attachments) : []
      };

      db.close();
      res.json(report);
    });
  } catch (error) {
    console.error('Error fetching report:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/error-reports/:id/asana-status - Check if Asana task was created for this report
router.get('/:id/asana-status', async (req, res) => {
  try {
    const db = getDatabase();
    const { id } = req.params;

    db.get('SELECT id, asana_task_id, asana_task_url, title, status FROM error_reports WHERE id = ?', [id], (err, row) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch error report' });
      }

      if (!row) {
        db.close();
        return res.status(404).json({ error: 'Error report not found' });
      }

      // Check if Asana task exists
      const hasAsanaTask = !!row.asana_task_id;

      db.close();
      res.json({
        reportId: row.id,
        reportTitle: row.title,
        reportStatus: row.status,
        asanaTaskCreated: hasAsanaTask,
        asanaTaskId: row.asana_task_id || null,
        asanaTaskUrl: row.asana_task_url || null,
        message: hasAsanaTask
          ? 'Asana task was created successfully'
          : 'No Asana task has been created for this report'
      });
    });
  } catch (error) {
    console.error('Error checking Asana status:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// POST /api/error-reports - Create new error report
router.post('/', upload.array('attachments', 5), async (req, res) => {
  try {
    // Validate request body
    const { error, value } = errorReportSchema.validate(req.body);
    if (error) {
      return res.status(400).json({ error: error.details[0].message });
    }

    const db = getDatabase();
    const { title, category, description, priority, email, location } = value;

    console.log(`📋 Creating error report for ${location}`);

    // Handle file attachments
    const attachments = req.files ? req.files.map(file => ({
      filename: file.filename,
      originalName: file.originalname,
      path: file.path,
      size: file.size
    })) : [];

    const attachmentsJson = JSON.stringify(attachments);

    const query = `
      INSERT INTO error_reports (title, category, description, priority, email, location, attachments)
      VALUES (?, ?, ?, ?, ?, ?, ?)
    `;

    db.run(query, [title, category, description, priority, email, location, attachmentsJson], function(err) {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to create error report' });
      }

      const reportId = this.lastID;

      // 获取完整的报告数据
      db.get('SELECT * FROM error_reports WHERE id = ?', [reportId], async (err, report) => {
        if (err) {
          console.error('Error fetching report:', err);
          db.close();
          return res.status(500).json({ error: 'Failed to fetch created report' });
        }

        // 1. 自动创建Asana任务（所有报告）
        let asanaTaskId = null;
        let asanaTaskUrl = null;

        console.log(`📋 Automatically creating Asana task for report #${reportId}...`);
        const asanaResult = await createAsanaTask(report, location);

        if (asanaResult.success) {
          asanaTaskId = asanaResult.taskId;
          asanaTaskUrl = asanaResult.taskUrl;
          console.log(`✅ Asana task created automatically: ${asanaTaskId}`);

          // 更新数据库保存Asana任务信息
          db.run(
            'UPDATE error_reports SET asana_task_id = ?, asana_task_url = ? WHERE id = ?',
            [asanaTaskId, asanaTaskUrl, reportId],
            (err) => {
              if (err) console.error('Error saving Asana task info:', err);
            }
          );
        } else {
          console.error(`❌ Failed to create Asana task automatically:`, asanaResult.error);
        }

        // 2. 发送Slack通知（带交互按钮和Asana任务链接）
        const slackResult = await sendErrorReportNotification(report, location, asanaTaskUrl);
        if (slackResult.success) {
          console.log(`✅ Slack notification sent for report ${reportId} to ${location}`);

          // 保存Slack消息ID到数据库，用于后续更新消息
          if (slackResult.messageTs) {
            db.run(
              'UPDATE error_reports SET slack_message_id = ? WHERE id = ?',
              [slackResult.messageTs, reportId],
              (err) => {
                if (err) console.error('Error saving Slack message ID:', err);
              }
            );
          }
        } else {
          console.error(`❌ Failed to send Slack notification to ${location}:`, slackResult.error);
        }

        db.close();
        
        // 返回响应
        res.status(201).json({
          id: reportId,
          message: 'Error report created successfully',
          report: {
            ...report,
            attachments,
            slack_sent: slackResult.success,
            asana_task_id: asanaTaskId,
            asana_task_url: asanaTaskUrl
          }
        });
      });
    });
  } catch (error) {
    console.error('Error creating report:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// PUT /api/error-reports/:id/status - Update report status
router.put('/:id/status', async (req, res) => {
  try {
    const { error, value } = statusUpdateSchema.validate(req.body);
    if (error) {
      return res.status(400).json({ error: error.details[0].message });
    }

    const db = getDatabase();
    const { id } = req.params;
    const { status, assigned_to } = value;

    const updateQuery = `
      UPDATE error_reports 
      SET status = ?, assigned_to = ?, updated_at = CURRENT_TIMESTAMP
      WHERE id = ?
    `;

    db.run(updateQuery, [status, assigned_to || null, id], function(err) {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to update report status' });
      }

      if (this.changes === 0) {
        db.close();
        return res.status(404).json({ error: 'Error report not found' });
      }

      // Get updated report for Slack notification
      db.get('SELECT * FROM error_reports WHERE id = ?', [id], (err, row) => {
        if (err) {
          console.error('Database error:', err);
          db.close();
          return res.status(500).json({ error: 'Failed to fetch updated report' });
        }

        // Send Slack notification for status update
        sendErrorReportStatusUpdate(row, row.location).then(result => {
          if (result.success) {
            console.log(`✅ Slack status update sent for report ${id} to ${row.location}`);
          } else {
            console.error(`❌ Failed to send Slack status update to ${row.location}:`, result.error);
          }
        });

        db.close();
        res.json({
          message: 'Report status updated successfully',
          report: row
        });
      });
    });
  } catch (error) {
    console.error('Error updating report status:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/error-reports/asana/custom-fields - Get available custom fields from Asana project
router.get('/asana/custom-fields', async (req, res) => {
  try {
    const { location = 'location1' } = req.query;

    console.log(`📋 Fetching Asana custom fields for ${location}...`);

    const result = await getProjectCustomFields(location);

    if (result.success) {
      res.json({
        success: true,
        location: result.location,
        projectId: result.projectId,
        customFields: result.customFields,
        instructions: {
          message: 'To enable auto-fill, add these custom field GIDs to your .env file',
          envVars: {
            'ASANA_CUSTOM_FIELD_REPORT_ID': 'GID of custom field for Report ID',
            'ASANA_CUSTOM_FIELD_LOCATION': 'GID of custom field for Location',
            'ASANA_CUSTOM_FIELD_CATEGORY': 'GID of custom field for Category',
            'ASANA_CUSTOM_FIELD_EMAIL': 'GID of custom field for Email',
            'ASANA_CUSTOM_FIELD_STATUS': 'GID of custom field for Status'
          },
          example: 'ASANA_CUSTOM_FIELD_REPORT_ID=1234567890123456'
        }
      });
    } else {
      res.status(500).json({
        success: false,
        error: result.error,
        details: result.details
      });
    }
  } catch (error) {
    console.error('Error fetching Asana custom fields:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/error-reports/stats/summary - Get report statistics
router.get('/stats/summary', async (req, res) => {
  try {
    const db = getDatabase();
    const { location } = req.query;

    let statsQuery = `
      SELECT 
        location,
        status,
        COUNT(*) as count
      FROM error_reports
    `;

    const params = [];
    if (location) {
      statsQuery += ' WHERE location = ?';
      params.push(location);
    }

    statsQuery += ' GROUP BY location, status';

    db.all(statsQuery, params, (err, rows) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch statistics' });
      }

      const stats = {
        total: 0,
        byLocation: {},
        byStatus: {}
      };

      rows.forEach(row => {
        // By location
        if (!stats.byLocation[row.location]) {
          stats.byLocation[row.location] = { total: 0, byStatus: {} };
        }
        stats.byLocation[row.location].total += row.count;
        stats.byLocation[row.location].byStatus[row.status] = row.count;

        // By status (overall)
        if (!stats.byStatus[row.status]) {
          stats.byStatus[row.status] = 0;
        }
        stats.byStatus[row.status] += row.count;

        stats.total += row.count;
      });

      db.close();
      res.json(stats);
    });
  } catch (error) {
    console.error('Error fetching statistics:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

export default router;