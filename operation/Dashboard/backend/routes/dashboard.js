import express from 'express';
import { getDatabase } from '../database/init.js';

const router = express.Router();

// GET /api/dashboard/overview - Get dashboard overview data
router.get('/overview', async (req, res) => {
  try {
    const db = getDatabase();
    const { location } = req.query;

    // Get error reports statistics
    let errorStatsQuery = `
      SELECT 
        location,
        COUNT(*) as total_reports,
        COUNT(CASE WHEN status = 'pending' THEN 1 END) as pending_reports,
        COUNT(CASE WHEN status = 'investigating' THEN 1 END) as investigating_reports,
        COUNT(CASE WHEN status = 'resolved' THEN 1 END) as resolved_reports,
        COUNT(CASE WHEN created_at >= datetime('now', '-7 days') THEN 1 END) as reports_this_week
      FROM error_reports
    `;

    const errorParams = [];
    if (location) {
      errorStatsQuery += ' WHERE location = ?';
      errorParams.push(location);
    }
    errorStatsQuery += ' GROUP BY location';

    // Get chat statistics
    let chatStatsQuery = `
      SELECT 
        location,
        COUNT(*) as total_messages,
        COUNT(DISTINCT client_id) as unique_clients,
        COUNT(CASE WHEN timestamp >= datetime('now', '-24 hours') THEN 1 END) as messages_today,
        COUNT(CASE WHEN is_sent_to_slack = 1 THEN 1 END) as slack_messages
      FROM chat_messages
    `;

    const chatParams = [];
    if (location) {
      chatStatsQuery += ' WHERE location = ?';
      chatParams.push(location);
    }
    chatStatsQuery += ' GROUP BY location';

    // Get robot data
    let robotStatsQuery = `
      SELECT 
        location,
        COUNT(*) as total_robots,
        COUNT(CASE WHEN status = 'active' THEN 1 END) as active_robots,
        COUNT(CASE WHEN status = 'idle' THEN 1 END) as idle_robots,
        COUNT(CASE WHEN status = 'error' THEN 1 END) as error_robots
      FROM dashboard_data
    `;

    const robotParams = [];
    if (location) {
      robotStatsQuery += ' WHERE location = ?';
      robotParams.push(location);
    }
    robotStatsQuery += ' GROUP BY location';

    db.all(errorStatsQuery, errorParams, (err, errorStats) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch error statistics' });
      }

      db.all(chatStatsQuery, chatParams, (err, chatStats) => {
        if (err) {
          console.error('Database error:', err);
          db.close();
          return res.status(500).json({ error: 'Failed to fetch chat statistics' });
        }

        db.all(robotStatsQuery, robotParams, (err, robotStats) => {
          if (err) {
            console.error('Database error:', err);
            db.close();
            return res.status(500).json({ error: 'Failed to fetch robot statistics' });
          }

          db.close();
          res.json({
            errorReports: errorStats,
            chat: chatStats,
            robots: robotStats,
            lastUpdated: new Date().toISOString()
          });
        });
      });
    });
  } catch (error) {
    console.error('Error fetching dashboard overview:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/dashboard/recent-activity - Get recent activity
router.get('/recent-activity', async (req, res) => {
  try {
    const db = getDatabase();
    const { limit = 20, location } = req.query;

    let activityQuery = `
      SELECT 
        'error_report' as type,
        id,
        title as description,
        created_at as timestamp,
        status,
        priority,
        location
      FROM error_reports
      WHERE created_at >= datetime('now', '-7 days')
    `;

    const params = [];
    if (location) {
      activityQuery += ' AND location = ?';
      params.push(location);
    }

    activityQuery += `
      UNION ALL
      
      SELECT 
        'chat_message' as type,
        id,
        message as description,
        timestamp,
        'message' as status,
        sender as priority,
        location
      FROM chat_messages
      WHERE timestamp >= datetime('now', '-7 days')
    `;

    if (location) {
      activityQuery += ' AND location = ?';
      params.push(location);
    }

    activityQuery += ' ORDER BY timestamp DESC LIMIT ?';
    params.push(parseInt(limit));

    db.all(activityQuery, params, (err, rows) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch recent activity' });
      }

      db.close();
      res.json({ activities: rows });
    });
  } catch (error) {
    console.error('Error fetching recent activity:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/dashboard/robot-status - Get robot status
router.get('/robot-status', async (req, res) => {
  try {
    const db = getDatabase();
    const { location } = req.query;

    let robotQuery = `
      SELECT 
        robot_id,
        status,
        battery_level,
        current_task,
        location,
        last_activity,
        data
      FROM dashboard_data
    `;

    const params = [];
    if (location) {
      robotQuery += ' WHERE location = ?';
      params.push(location);
    }

    robotQuery += ' ORDER BY last_activity DESC';

    db.all(robotQuery, params, (err, rows) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch robot status' });
      }

      const robots = rows.map(robot => ({
        ...robot,
        data: robot.data ? JSON.parse(robot.data) : {}
      }));

      db.close();
      res.json({ robots });
    });
  } catch (error) {
    console.error('Error fetching robot status:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// POST /api/dashboard/robot-data - Update robot data
router.post('/robot-data', async (req, res) => {
  try {
    const { robotId, status, batteryLevel, currentTask, location, data } = req.body;

    if (!robotId) {
      return res.status(400).json({ error: 'Robot ID is required' });
    }

    const db = getDatabase();
    const query = `
      INSERT OR REPLACE INTO dashboard_data (robot_id, status, battery_level, current_task, location, data, last_activity)
      VALUES (?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
    `;

    const dataJson = data ? JSON.stringify(data) : null;

    db.run(query, [robotId, status, batteryLevel, currentTask, location || 'location1', dataJson], function(err) {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to update robot data' });
      }

      db.close();
      res.json({
        message: 'Robot data updated successfully',
        robotId,
        location: location || 'location1',
        timestamp: new Date().toISOString()
      });
    });
  } catch (error) {
    console.error('Error updating robot data:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

// GET /api/dashboard/system-health - Get system health metrics
router.get('/system-health', async (req, res) => {
  try {
    const db = getDatabase();
    const { location } = req.query;

    let metricsQuery = `
      SELECT 
        (SELECT COUNT(*) FROM error_reports WHERE status = 'pending'${location ? ' AND location = ?' : ''}) as pending_errors,
        (SELECT COUNT(*) FROM chat_messages WHERE timestamp >= datetime('now', '-1 hour')${location ? ' AND location = ?' : ''}) as recent_messages,
        (SELECT COUNT(*) FROM dashboard_data WHERE status = 'error'${location ? ' AND location = ?' : ''}) as robot_errors,
        (SELECT COUNT(*) FROM dashboard_data WHERE status = 'active'${location ? ' AND location = ?' : ''}) as active_robots
    `;

    const params = location ? [location, location, location, location] : [];

    db.get(metricsQuery, params, (err, metrics) => {
      if (err) {
        console.error('Database error:', err);
        db.close();
        return res.status(500).json({ error: 'Failed to fetch system metrics' });
      }

      // Calculate health score (0-100)
      let healthScore = 100;
      
      if (metrics.pending_errors > 5) healthScore -= 20;
      if (metrics.robot_errors > 0) healthScore -= 30;
      if (metrics.active_robots === 0) healthScore -= 10;

      const healthStatus = healthScore >= 80 ? 'healthy' : 
                          healthScore >= 60 ? 'warning' : 'critical';

      db.close();
      res.json({
        healthScore,
        healthStatus,
        metrics,
        location: location || 'all',
        lastChecked: new Date().toISOString()
      });
    });
  } catch (error) {
    console.error('Error fetching system health:', error);
    res.status(500).json({ error: 'Internal server error' });
  }
});

export default router;