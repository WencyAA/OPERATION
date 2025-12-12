import { Card, CardContent, CardHeader, CardTitle } from "./ui/card";
import { Badge } from "./ui/badge";
import { Clock, Activity } from "lucide-react";
import { getRobotColors, getRobotStateText } from "./ui/utils";

export function RobotStatusPanel({ robotState, lastRunTime }) {
  const colors = getRobotColors(robotState);

  return (
    <Card className="w-full">
      <CardHeader className="pb-3 bg-blue-0 border-b">
        <CardTitle className="flex items-center gap-2 text-3xl">
          <Activity className="w-5 h-5" />
          Robot Status
        </CardTitle>
      </CardHeader>
      <CardContent className="pt-4 space-y-4">
        <div className="space-y-2">
          <div className="flex items-center justify-between">
            <span className="text-2xl text-gray-600">Status</span>
            <Badge className={`${colors.badge} text-base px-3 py-1`}>
              {getRobotStateText(robotState)}
            </Badge>
          </div>
          
          <div className="flex items-center justify-between">
            <span className="text-lg text-gray-600 flex items-center gap-2">
              <Clock className="w-4 h-4" />
              Last Run
            </span>
            <span className="font-mono text-lg">{lastRunTime}</span>
          </div>
        </div>

        {/* Visual indicator */}
        <div className="flex items-center justify-center pt-2">
          <div className={`w-16 h-16 rounded-full ${colors.solid} opacity-20 flex items-center justify-center`}>
            <div className={`w-10 h-10 rounded-full ${colors.solid}`}></div>
          </div>
        </div>
      </CardContent>
    </Card>
  );
}