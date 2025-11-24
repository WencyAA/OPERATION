import { Card, CardContent, CardHeader, CardTitle } from "./ui/card";
import { Button } from "./ui/button";
import { Play, Pause, RotateCcw, CheckCircle, StopCircle, Settings } from "lucide-react";

export function ControlPanel({
  robotState,
  onStart,
  onPause,
  onResume,
  onComplete,
  onStop,
}) {
  return (
    <Card className="w-full">
      <CardHeader className="pb-3 bg-gray-50 border-b">
        <CardTitle className="flex items-center gap-2">
          <Settings className="w-5 h-5" />
          Control Robot
        </CardTitle>
      </CardHeader>
      <CardContent className="pt-4">
        <div className="space-y-3">
          {/* Start Button */}
          <Button
            onClick={onStart}
            disabled={robotState === "running" || robotState === "paused"}
            className="w-full bg-green-600 hover:bg-green-700 text-white"
          >
            <Play className="w-4 h-4 mr-2" />
            Start
          </Button>

          {/* Pause Button */}
          <Button
            onClick={onPause}
            disabled={robotState !== "running"}
            variant="outline"
            className="w-full border-yellow-500 text-yellow-600 hover:bg-yellow-50"
          >
            <Pause className="w-4 h-4 mr-2" />
            Pause
          </Button>

          {/* Resume Button */}
          <Button
            onClick={onResume}
            disabled={robotState !== "paused"}
            variant="outline"
            className="w-full border-blue-500 text-blue-600 hover:bg-blue-50"
          >
            <RotateCcw className="w-4 h-4 mr-2" />
            Resume
          </Button>

          {/* Complete Button */}
          <Button
            onClick={onComplete}
            disabled={robotState !== "running" && robotState !== "paused"}
            variant="outline"
            className="w-full border-green-500 text-green-600 hover:bg-green-50"
          >
            <CheckCircle className="w-4 h-4 mr-2" />
            Complete
          </Button>

          {/* Stop Button */}
          <Button
            onClick={onStop}
            disabled={robotState === "idle" || robotState === "completed"}
            variant="outline"
            className="w-full border-red-500 text-red-600 hover:bg-red-50"
          >
            <StopCircle className="w-4 h-4 mr-2" />
            Stop
          </Button>
        </div>
      </CardContent>
    </Card>
  );
}