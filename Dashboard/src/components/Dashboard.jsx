import { useState, useEffect } from "react";
import { RobotMonitor } from "./RobotMonitor";
import { RobotStatusPanel } from "./RobotStatusPanel";
import { AlertPanel } from "./AlertPanel";
import { toast } from "sonner";
import { useRosConnection } from "../hooks/useRosConnection";

export function Dashboard() {
  // Connect to ROS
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
  
  // Local drawer states (fallback when ROS not connected)
  const [localDrawerStates, setLocalDrawerStates] = useState({
    1: "nothing",
    2: "nothing",
    3: "nothing",
    4: "nothing",
    5: "nothing",
    6: "nothing",
    7: "nothing",
    8: "nothing",
  });

  // Use ROS drawer data if connected, otherwise use local state
  const drawerStates = connected && Object.keys(drawerData).length > 0
    ? Object.keys(drawerData).reduce((acc, drawerId) => {
        acc[drawerId] = drawerData[drawerId].status;
        return acc;
      }, {})
    : localDrawerStates;

  const [alerts, setAlerts] = useState([
    { id: 1, drawer: 1, message: "Drawer 1 full", status: "issue", timestamp: "10:30" },
    { id: 2, drawer: 7, message: "Drawer 7 missing", status: "issue", timestamp: "11:45" },
  ]);

  // Sync robot state from ROS
  useEffect(() => {
    if (connected && robotData.status) {
      setRobotState(robotData.status);
    }
    if (robotData.lastRunTime) {
      setLastRunTime(robotData.lastRunTime);
    }
  }, [connected, robotData]);

  // Auto-generate alerts when drawers become full (from ROS data)
  useEffect(() => {
    if (!connected || Object.keys(drawerData).length === 0) return;

    Object.entries(drawerData).forEach(([drawerId, drawer]) => {
      const drawerIdNum = parseInt(drawerId);

      // If drawer is full or near full
      if (drawer.status === 'full' || drawer.fullnessPercent >= 80) {
        // Check if we already have an alert for this drawer
        const existingAlert = alerts.find(
          a => a.drawer === drawerIdNum && a.status === 'issue'
        );

        if (!existingAlert) {
          const message = drawer.status === 'full'
            ? `Drawer ${drawerIdNum} is FULL! (${drawer.itemCount}/${drawer.capacity} items)`
            : `Drawer ${drawerIdNum} is ${Math.round(drawer.fullnessPercent)}% full`;

          const newAlert = {
            id: Date.now(),
            drawer: drawerIdNum,
            message,
            status: 'issue',
            timestamp: new Date().toLocaleTimeString()
          };

          setAlerts(prev => [...prev, newAlert]);
          toast.warning(`Alert: ${message}`);
        }
      }
    });
  }, [drawerData, connected, alerts]);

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
      // Fallback for testing without ROS
      setRobotState("running");
      const now = new Date();
      setLastRunTime(`${now.getHours()}:${String(now.getMinutes()).padStart(2, '0')}`);
      toast.info("Robot started (simulation mode - ROS not connected)");
    }
  };

  const handlePause = () => {
    if (connected) {
      if (pauseRobot()) {
        setRobotState("paused");
        toast.info("Robot paused via ROS");
      } else {
        toast.error("Failed to pause robot");
      }
    } else {
      setRobotState("paused");
      toast.info("Robot paused (simulation mode)");
    }
  };

  const handleResume = () => {
    if (connected) {
      if (resumeRobot()) {
        setRobotState("running");
        toast.info("Robot resumed via ROS");
      } else {
        toast.error("Failed to resume robot");
      }
    } else {
      setRobotState("running");
      toast.info("Robot resumed (simulation mode)");
    }
  };

  const handleStop = () => {
    if (connected) {
      if (stopRobot()) {
        setRobotState("idle");
        toast.error("Robot stopped via ROS");
      } else {
        toast.error("Failed to stop robot");
      }
    } else {
      setRobotState("idle");
      toast.error("Robot stopped (simulation mode)");
    }
  };

  const handleComplete = () => {
    setRobotState("completed");
    toast.success("Task completed");
    setTimeout(() => {
      setRobotState("idle");
    }, 2000);
  };

  const handleResolveAlert = (alertId, drawerNumber) => {
    const drawerState = drawerStates[drawerNumber];
    
    if (drawerState === "full" || drawerState === "miss") {
      const issueType = drawerState === "full" ? "still full" : "still missing";
      toast.warning(`Warning: Drawer ${drawerNumber} is ${issueType}!`, {
        description: "Please fix the drawer issue before resolving the alert.",
        duration: 4000,
      });
      return;
    }
    
    setAlerts(alerts.map(alert => 
      alert.id === alertId ? { ...alert, status: "resolved" } : alert
    ));
    
    toast.success(`Alert resolved for Drawer ${drawerNumber}`);
  };

  return (
    <div className="p-6 bg-blue-50 h-full">
      {/* ROS Connection Status Indicator */}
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
            
            {/* Drawer Status Buttons */}
            <div className="bg-white rounded-lg shadow-sm p-3">
              <h3 className="mb-4 text-2xl">Drawer Status</h3>
              <div className="grid grid-cols-4 md:grid-cols-8 gap-3">
                {[1, 2, 3, 4, 5, 6, 7, 8].map((drawerNum) => {
                  const drawer = drawerData[drawerNum];
                  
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
                          drawerStates[drawerNum] === "full" 
                            ? "bg-red-100 text-red-700"
                            : drawerStates[drawerNum] === "miss"
                            ? "bg-yellow-100 text-yellow-700"
                            : "bg-gray-100 text-gray-600"
                        }`}>
                          {drawerStates[drawerNum] === "full" && "Full"}
                          {drawerStates[drawerNum] === "miss" && "Near Full"}
                          {drawerStates[drawerNum] === "nothing" && "OK"}
                        </div>
                        
                        {/* Show item count if ROS connected */}
                        {connected && drawer && (
                          <div className="text-xs text-gray-500">
                            {drawer.itemCount}/{drawer.capacity} items
                            <br />
                            ({Math.round(drawer.fullnessPercent)}%)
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