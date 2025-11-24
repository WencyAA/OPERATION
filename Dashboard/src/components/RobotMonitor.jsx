import { Card, CardContent, CardHeader, CardTitle } from "./ui/card";
import { Bot } from "lucide-react";
import { RobotControl } from "./RobotControl";
import { RobotStatusDisplay } from "./RobotStatusDisplay";
import { getRobotColors } from "./ui/utils";

export function RobotMonitor({ 
  robotState, 
  selectedDrawer,
  onStart,
  onPause,
  onResume,
  onComplete,
  onStop
}) {
  const colors = getRobotColors(robotState);

  // go back classname by status
  const getRobotAnimationClass = () => {
    return robotState === "running" ? "animate-pulse" : "";
  };

  return (
    <Card className="w-full">
      <CardHeader className="bg-blue-0  py-4">
        <div className="flex items-center justify-between">
          <CardTitle className="text-3xl">Robot Monitoring</CardTitle>
          <RobotControl
            robotState={robotState}
            onStart={onStart}
            onPause={onPause}
            onResume={onResume}
            onComplete={onComplete}
            onStop={onStop}
          />
        </div>
      </CardHeader>
      
      <CardContent className="p-0">
        {/* robo statu main area */}
        <div className="relative w-full h-[40rem] bg-gradient-to-br from-gray-50 to-gray-100 overflow-hidden">
          {/* bg*/}
          <div className="absolute inset-0 opacity-5">
            <svg width="100%" height="100%">
              <defs>
                <pattern id="monitor-grid" width="30" height="30" patternUnits="userSpaceOnUse">
                  <path d="M 30 0 L 0 0 0 30" fill="none" stroke="#000" strokeWidth="1"/>
                </pattern>
              </defs>
              <rect width="100%" height="100%" fill="url(#monitor-grid)" />
            </svg>
          </div>

          {/* icon- add video*/}
          <div className="absolute inset-0 flex items-center justify-center">
            <div className="relative ">
              <div className={`${colors.text} ${getRobotAnimationClass()}`}>
                <Bot size={120} strokeWidth={1.5} />
              </div>
              
              {/*running*/}
              {robotState === "running" && (
                <div className="absolute inset-0 flex items-center justify-center">
                  <div className={`w-40 h-40 border-4 ${colors.ring} rounded-full opacity-20 animate-ping`}></div>
                </div>
              )}

              {/* Drawer */}
              {selectedDrawer && (
                <div className="absolute -top-8 left-1/2 transform -translate-x-1/2 bg-gray-800 text-white px-3 py-1 rounded text-xl whitespace-nowrap">
                  Drawer {selectedDrawer} Selected
                </div>
              )}
            </div>
          </div>

          {/* current state*/}
          <div className="absolute bottom-6 left-6 bg-white/90 backdrop-blur-sm rounded-lg px-4 py-2 shadow-sm">
            <div className="text-xl text-gray-500 mb-1">Current State</div>
            <div className="font-medium capitalize text-xl">{robotState}</div>
          </div>

          {/* conner tag */}
          <div className="absolute top-4 left-4 bg-white/80 backdrop-blur-sm rounded px-3 py-1 text-xl text-gray-600">
            Roborobo
          </div>
          {/*for online check,my need api*/}
          <div className="absolute top-4 right-4 bg-white/80 backdrop-blur-sm rounded px-3 py-1 text-xl text-gray-600">
            Online
          </div>
        </div>

        {/* Status panel*/}
        
      </CardContent>
    </Card>
  );
}