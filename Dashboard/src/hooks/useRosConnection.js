import { useEffect, useState, useCallback } from 'react';

export const useRosConnection = (rosBridgeUrl = 'ws://localhost:9090') => {
  const [ros, setRos] = useState(null);
  const [connected, setConnected] = useState(false);
  
  // Robot status data
  const [robotData, setRobotData] = useState({
    status: 'idle',
    battery: 100,
    currentTask: 'None',
    lastRunTime: null,
  });

  // Drawer status data
  const [drawerData, setDrawerData] = useState({});

  // Log helper
  const log = useCallback((message, data = null) => {
    const timestamp = new Date().toLocaleTimeString();
    if (data) {
      console.log(`[${timestamp}] 🤖 ROS:`, message, data);
    } else {
      console.log(`[${timestamp}] 🤖 ROS:`, message);
    }
  }, []);

  // Initialize ROS connection
  useEffect(() => {
    // Check if ROSLIB is loaded from CDN
    if (typeof window.ROSLIB === 'undefined') {
      console.error('❌ ROSLIB not loaded. Make sure the CDN script is in index.html');
      return;
    }

    log(`Connecting to ROS Bridge at ${rosBridgeUrl}...`);

    let rosInstance;
    
    try {
      rosInstance = new window.ROSLIB.Ros({
        url: rosBridgeUrl
      });

      rosInstance.on('connection', () => {
        log('✅ Connected to ROS Bridge');
        setConnected(true);
      });

      rosInstance.on('error', (error) => {
        console.error('❌ ROS connection error:', error);
        setConnected(false);
      });

      rosInstance.on('close', () => {
        log('⚠️  ROS connection closed, will retry in 5 seconds...');
        setConnected(false);
        
        setTimeout(() => {
          log('🔄 Attempting to reconnect...');
          try {
            rosInstance.connect(rosBridgeUrl);
          } catch (error) {
            console.error('Reconnection failed:', error);
          }
        }, 5000);
      });

      setRos(rosInstance);
    } catch (error) {
      console.error('Failed to create ROS instance:', error);
    }

    return () => {
      if (rosInstance) {
        try {
          rosInstance.close();
        } catch (error) {
          console.error('Error closing ROS connection:', error);
        }
      }
    };
  }, [rosBridgeUrl, log]);

  // Subscribe to ROS topics when connected
  useEffect(() => {
    if (!ros || !connected || typeof window.ROSLIB === 'undefined') return;

    log('📡 Subscribing to ROS topics...');

    // DRAWER STATUS TOPIC
    const drawerStatusTopic = new window.ROSLIB.Topic({
      ros: ros,
      name: '/drawer_status',
      messageType: 'move_program_interfaces/DrawerArrayStatus'
    });

    drawerStatusTopic.subscribe((message) => {
      log('📦 Received drawer status update');
      
      const newDrawerData = {};
      
      if (message.drawers && Array.isArray(message.drawers)) {
        message.drawers.forEach(drawer => {
          let uiStatus = 'nothing';
          
          if (drawer.status === 'full') {
            uiStatus = 'full';
          } else if (drawer.status === 'near_full') {
            uiStatus = 'miss';
          } else if (drawer.status === 'ok' && drawer.item_count > 0) {
            uiStatus = 'nothing'; 
          }
          
          newDrawerData[drawer.drawer_id] = {
            status: uiStatus,
            itemCount: drawer.item_count,
            capacity: drawer.capacity,
            fullnessPercent: drawer.fullness_percent,
            objectType: drawer.object_type
          };
        });
        
        setDrawerData(newDrawerData);
        log(`Updated ${Object.keys(newDrawerData).length} drawers`);
      }
    });

    // PLACEMENT EVENT TOPIC
    const placementEventTopic = new window.ROSLIB.Topic({
      ros: ros,
      name: '/placement_event',
      messageType: 'move_program_interfaces/PlacementEvent'
    });

    placementEventTopic.subscribe((message) => {
      if (message.success) {
        log(`✅ Item placed: ${message.object_type} → drawer ${message.drawer_id}`);
      } else {
        log(`❌ Placement failed: ${message.object_type} → ${message.failure_reason}`);
      }
    });

    // ROBOT STATUS TOPICS
    const robotStatusTopic = new window.ROSLIB.Topic({
      ros: ros,
      name: '/robot_status',
      messageType: 'std_msgs/String'
    });

    robotStatusTopic.subscribe((message) => {
      log(`🤖 Robot status: ${message.data}`);
      setRobotData(prev => ({
        ...prev,
        status: message.data,
        lastRunTime: new Date().toLocaleTimeString()
      }));
    });

    const batteryTopic = new window.ROSLIB.Topic({
      ros: ros,
      name: '/battery_state',
      messageType: 'sensor_msgs/BatteryState'
    });

    batteryTopic.subscribe((message) => {
      const batteryPercent = Math.round(message.percentage * 100);
      log(`🔋 Battery: ${batteryPercent}%`);
      setRobotData(prev => ({
        ...prev,
        battery: batteryPercent
      }));
    });

    const taskTopic = new window.ROSLIB.Topic({
      ros: ros,
      name: '/current_task',
      messageType: 'std_msgs/String'
    });

    taskTopic.subscribe((message) => {
      log(`📋 Current task: ${message.data}`);
      setRobotData(prev => ({
        ...prev,
        currentTask: message.data
      }));
    });

    return () => {
      log('🧹 Cleaning up subscriptions...');
      try {
        drawerStatusTopic.unsubscribe();
        placementEventTopic.unsubscribe();
        robotStatusTopic.unsubscribe();
        batteryTopic.unsubscribe();
        taskTopic.unsubscribe();
      } catch (error) {
        console.error('Error unsubscribing:', error);
      }
    };
  }, [ros, connected, log]);

  // ROBOT CONTROL FUNCTIONS
  const startRobot = useCallback(() => {
    if (!ros || !connected || typeof window.ROSLIB === 'undefined') {
      console.warn('Cannot start robot: not connected to ROS');
      return false;
    }

    log('🚀 Starting robot...');
    
    try {
      const controlTopic = new window.ROSLIB.Topic({
        ros: ros,
        name: '/robot_control',
        messageType: 'std_msgs/String'
      });

      const message = new window.ROSLIB.Message({
        data: 'start'
      });

      controlTopic.publish(message);
      log('✅ Start command sent');
      return true;
    } catch (error) {
      console.error('Error starting robot:', error);
      return false;
    }
  }, [ros, connected, log]);

  const pauseRobot = useCallback(() => {
    if (!ros || !connected || typeof window.ROSLIB === 'undefined') {
      console.warn('Cannot pause robot: not connected to ROS');
      return false;
    }

    log('⏸️  Pausing robot...');
    
    try {
      const controlTopic = new window.ROSLIB.Topic({
        ros: ros,
        name: '/robot_control',
        messageType: 'std_msgs/String'
      });

      const message = new window.ROSLIB.Message({
        data: 'pause'
      });

      controlTopic.publish(message);
      log('✅ Pause command sent');
      return true;
    } catch (error) {
      console.error('Error pausing robot:', error);
      return false;
    }
  }, [ros, connected, log]);

  const stopRobot = useCallback(() => {
    if (!ros || !connected || typeof window.ROSLIB === 'undefined') {
      console.warn('Cannot stop robot: not connected to ROS');
      return false;
    }

    log('⏹️  Stopping robot...');
    
    try {
      const controlTopic = new window.ROSLIB.Topic({
        ros: ros,
        name: '/robot_control',
        messageType: 'std_msgs/String'
      });

      const message = new window.ROSLIB.Message({
        data: 'stop'
      });

      controlTopic.publish(message);
      log('✅ Stop command sent');
      return true;
    } catch (error) {
      console.error('Error stopping robot:', error);
      return false;
    }
  }, [ros, connected, log]);

  const resumeRobot = useCallback(() => {
    if (!ros || !connected || typeof window.ROSLIB === 'undefined') {
      console.warn('Cannot resume robot: not connected to ROS');
      return false;
    }

    log('▶️  Resuming robot...');
    
    try {
      const controlTopic = new window.ROSLIB.Topic({
        ros: ros,
        name: '/robot_control',
        messageType: 'std_msgs/String'
      });

      const message = new window.ROSLIB.Message({
        data: 'resume'
      });

      controlTopic.publish(message);
      log('✅ Resume command sent');
      return true;
    } catch (error) {
      console.error('Error resuming robot:', error);
      return false;
    }
  }, [ros, connected, log]);

  return {
    ros,
    connected,
    robotData,
    drawerData,
    startRobot,
    pauseRobot,
    stopRobot,
    resumeRobot,
  };
};