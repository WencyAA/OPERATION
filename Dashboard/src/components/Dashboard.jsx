import { useState, useEffect, useRef } from "react";
import { RobotMonitor } from "./RobotMonitor";
import { RobotStatusPanel } from "./RobotStatusPanel";
import { AlertPanel } from "./AlertPanel";
import { toast } from "sonner";
import { useRosConnection } from "../hooks/useRosConnection";

export function Dashboard() {
  const { 
    connected, 
    robotData, 
    drawerData, 
    startRobot, 
    pauseRobot, 
    stopRobot, 
    resumeRobot 
  } = useRosConnection();

  const [robotState, setRobotState] = useState("idle");
  const [lastRunTime, setLastRunTime] = useState("14:30");
  const [selectedDrawer, setSelectedDrawer] = useState(null);
  
  const [localDrawerStates, setLocalDrawerStates] = useState({
    1: "nothing", 2: "nothing", 3: "nothing", 4: "nothing",
    5: "nothing", 6: "nothing", 7: "nothing", 8: "nothing",
  });

  const [alerts, setAlerts] = useState([
    { id: 1, drawer: 1, message: "Drawer 1 full", status: "issue", timestamp: "10:30" },
    { id: 2, drawer: 7, message: "Drawer 7 missing", status: "issue", timestamp: "11:45" },
  ]);

  // Track which drawers have already triggered alerts
  const alertedDrawersRef = useRef(new Set());

  // Use ROS drawer data if connected
  const drawerStates = connected && Object.keys(drawerData).length > 0
    ? Object.keys(drawerData).reduce((acc, drawerId) => {
        acc[drawerId] = drawerData[drawerId].status;
        return acc;
      }, {})
    : localDrawerStates;

  // Sync robot state from ROS
  useEffect(() => {
    if (connected && robotData.status) {
      setRobotState(robotData.status);
    }
    if (robotData.lastRunTime) {
      setLastRunTime(robotData.lastRunTime);
    }
  }, [connected, robotData]);

  // Auto-generate alerts when drawers become full (FIXED - no infinite loop)
  useEffect(() => {
    if (!connected || Object.keys(drawerData).length === 0) return;

    Object.entries(drawerData).forEach(([drawerId, drawer]) => {
      const drawerIdNum = parseInt(drawerId);
      const alertKey = `${drawerIdNum}-${drawer.status}`;

      // Only create alert if drawer is problematic AND we haven't alerted yet
      const needsAlert = 
        (drawer.status === 'full' || drawer.fullnessPercent >= 80) &&
        !alertedDrawersRef.current.has(alertKey);

      if (needsAlert) {
        // Check if we already have an active alert for this drawer
        const existingAlert = alerts.find(
          a => a.drawer === drawerIdNum && a.status === 'issue'
        );

        if (!existingAlert) {
          const message = drawer.status === 'full'
            ? `Drawer ${drawerIdNum} is FULL! (${drawer.itemCount}/${drawer.capacity} items)`
            : `Drawer ${drawerIdNum} is ${Math.round(drawer.fullnessPercent)}% full`;

          const newAlert = {
            id: Date.now() + drawerIdNum, // Unique ID
            drawer: drawerIdNum,
            message,
            status: 'issue',
            timestamp: new Date().toLocaleTimeString()
          };

          setAlerts(prev => [...prev, newAlert]);
          alertedDrawersRef.current.add(alertKey);
          toast.warning(`Alert: ${message}`);
        }
      }

      // Clear alert tracking if drawer is back to OK
      if (drawer.status === 'ok' && drawer.fullnessPercent < 80) {
        alertedDrawersRef.current.delete(`${drawerIdNum}-full`);
        alertedDrawersRef.current.delete(`${drawerIdNum}-near_full`);
      }
    });
  }, [drawerData, connected]); // Removed 'alerts' from dependencies

  // Robot control handlers
  const handleStart = () => {
    if (connected) {
      if (startRobot()) {
        setRobotState("running");
        const now = new Date();
        setLastRunTime(`${now.getHours()}:${String(now.getMinutes()).padStart(2, '0')}`);
        toast.success("Robot started via ROS");
      } else {
        toast.error("Failed to start robot");
      }
    } else {
      setRobotState("running");
      const now = new Date();
      setLastRunTime(`${now.getHours()}:${String(now.getMinutes()).padStart(2, '0')}`);
      toast.info("Robot started (simulation mode - ROS not connected)");
    }
  };

  const handlePause = () => {
    if (connected && pauseRobot()) {
      setRobotState("paused");
      toast.info("Robot paused via ROS");
    } else {
      setRobotState("paused");
      toast.info("Robot paused (simulation mode)");
    }
  };

  const handleResume = () => {
    if (connected && resumeRobot()) {
      setRobotState("running");
      toast.info("Robot resumed via ROS");
    } else {
      setRobotState("running");
      toast.info("Robot resumed (simulation mode)");
    }
  };

  const handleStop = () => {
    if (connected && stopRobot()) {
      setRobotState("idle");
      toast.error("Robot stopped via ROS");
    } else {
      setRobotState("idle");
      toast.error("Robot stopped (simulation mode)");
    }
  };

  const handleResolveAlert = (alertId, drawerNumber) => {
    // Check actual ROS data if connected
    if (connected && drawerData[drawerNumber]) {
      const drawer = drawerData[drawerNumber];
      
      if (drawer.status === 'full' || drawer.fullnessPercent >= 80) {
        const issueType = drawer.status === 'full' ? 'still full' : 'still near full';
        toast.warning(`Warning: Drawer ${drawerNumber} is ${issueType}!`, {
          description: "Please fix the drawer issue before resolving the alert.",
          duration: 4000,
        });
        return;
      }
    } else {
      // Fallback to local state when not connected
      const drawerState = drawerStates[drawerNumber];
      if (drawerState === "full" || drawerState === "miss") {
        const issueType = drawerState === "full" ? "still full" : "still near full";
        toast.warning(`Warning: Drawer ${drawerNumber} is ${issueType}!`, {
          description: "Please fix the drawer issue before resolving the alert.",
          duration: 4000,
        });
        return;
      }
    }
    
    // Resolve alert
    setAlerts(alerts.map(alert => 
      alert.id === alertId ? { ...alert, status: "resolved" } : alert
    ));
    
    // Clear from tracking
    alertedDrawersRef.current.delete(`${drawerNumber}-full`);
    alertedDrawersRef.current.delete(`${drawerNumber}-near_full`);
    
    toast.success(`Alert resolved for Drawer ${drawerNumber}`);
  };

  return (
    <div className="p-6 bg-blue-50 h-full">
      {/* ROS Connection Status */}
      <div className="absolute top-4 right-4 z-50">
        <div className={`flex items-center gap-2 px-3 py-1 rounded-full text-sm font-medium transition-all ${
          connected
            ? 'bg-green-500/20 text-green-700 border border-green-500/30'
            : 'bg-red-500/20 text-red-700 border border-red-500/30'
        }`}>
          <div className={`w-2 h-2 rounded-full ${
            connected ? 'bg-green-500 animate-pulse' : 'bg-red-500'
          }`} />
          {connected ? 'ROS Connected' : 'ROS Disconnected'}
        </div>
      </div>

      <div className="w-full px-4">
        <div className="grid grid-cols-1 lg:grid-cols-4 gap-6">
          {/* Left Sidebar */}
          <div className="space-y-4">
            <RobotStatusPanel 
              robotState={robotState}
              lastRunTime={lastRunTime}
              battery={robotData.battery}
              currentTask={robotData.currentTask}
              onStart={handleStart}
              onPause={handlePause}
              onResume={handleResume}
              onStop={handleStop}
            />
            
            <AlertPanel 
              alerts={alerts}
              onResolve={handleResolveAlert}
              drawerStates={drawerStates}
            />
          </div>
          
          {/* Right Main Area */}
          <div className="lg:col-span-3 space-y-6">
            <RobotMonitor 
              robotState={robotState}
              selectedDrawer={selectedDrawer}
              onSelectDrawer={setSelectedDrawer}
            />
            
            {/* Drawer Status Grid */}
            <div className="bg-white rounded-lg shadow-sm p-3">
              <h3 className="mb-4 text-2xl">Drawer Status</h3>
              <div className="grid grid-cols-4 md:grid-cols-8 gap-3">
                {[1, 2, 3, 4, 5, 6, 7, 8].map((drawerNum) => {
                  const drawer = drawerData[drawerNum];
                  const status = drawerStates[drawerNum] || 'nothing';
                  
                  return (
                    <button
                      key={drawerNum}
                      onClick={() => setSelectedDrawer(drawerNum)}
                      className={`p-4 rounded-lg border-2 transition-all hover:shadow-md ${
                        selectedDrawer === drawerNum 
                          ? 'border-gray-600 bg-gray-50' 
                          : 'border-gray-200'
                      }`}
                    >
                      <div className="space-y-2">
                        <div className="text-xl text-gray-600">Drawer {drawerNum}</div>
                        <div className={`px-2 py-1 rounded text-xl ${
                          status === "full" 
                            ? "bg-red-100 text-red-700"
                            : status === "miss"
                            ? "bg-yellow-100 text-yellow-700"
                            : "bg-gray-100 text-gray-600"
                        }`}>
                          {status === "full" && "Full"}
                          {status === "miss" && "Near Full"}
                          {(status === "nothing" || status === "ok") && "OK"}
                        </div>
                        
                        {/* Show ROS data if available */}
                        {connected && drawer && (
                          <div className="text-xs text-gray-500">
                            {drawer.itemCount}/{drawer.capacity}
                            <br />
                            ({Math.round(drawer.fullnessPercent)}%)
                            {drawer.objectType && (
                              <>
                                <br />
                                {drawer.objectType}
                              </>
                            )}
                          </div>
                        )}
                      </div>
                    </button>
                  );
                })}
              </div>
            </div>
          </div>
        </div>
      </div>
    </div>
  );
}