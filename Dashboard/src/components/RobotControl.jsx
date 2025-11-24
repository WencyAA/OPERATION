import { Button } from "./ui/button";
import { Play, Pause, RotateCcw, CheckCircle, StopCircle, ChevronDown, Settings } from "lucide-react";
import {
  DropdownMenu,
  DropdownMenuContent,
  DropdownMenuItem,
  DropdownMenuTrigger,
  DropdownMenuSeparator,
} from "./ui/dropdown-menu";

export function RobotControl({ 
  robotState,
  onStart,
  onPause,
  onResume,
  onComplete,
  onStop
}) {
  return (
    <DropdownMenu>
      <DropdownMenuTrigger asChild>
      <Button variant="outline"  className="gap-3 px-8 py-5 text-xl h-10">
      <Settings className="w-7 h-7" />
          Actions
          <ChevronDown className="w-5 h-5" />
        </Button>
      </DropdownMenuTrigger>
      <DropdownMenuContent align="end" className="w-48">
        <DropdownMenuItem
          onClick={onStart}
          disabled={robotState === "running" || robotState === "paused"}
          className="cursor-pointer"
        >
          <Play className="w-4 h-4 mr-2 text-green-600" />
          <span className="text-lg">Start Robot</span>
        </DropdownMenuItem>
        
        <DropdownMenuSeparator />
        
        <DropdownMenuItem
          onClick={onPause}
          disabled={robotState !== "running"}
          className="cursor-pointer"
        >
          <Pause className="w-4 h-4 mr-2 text-yellow-600" />
          <span className="text-lg">Pause</span>
        </DropdownMenuItem>
        
        <DropdownMenuItem
          onClick={onResume}
          disabled={robotState !== "paused"}
          className="cursor-pointer"
        >
          <RotateCcw className="w-4 h-4 mr-2 text-blue-600" />
          <span className="text-lg">Resume</span>
        </DropdownMenuItem>
        
        <DropdownMenuSeparator />
        
        <DropdownMenuItem
          onClick={onComplete}
          disabled={robotState !== "running" && robotState !== "paused"}
          className="cursor-pointer"
        >
          <CheckCircle className="w-4 h-4 mr-2 text-green-600" />
          <span className="text-lg">Complete Task</span>
        </DropdownMenuItem>
        
        <DropdownMenuItem
          onClick={onStop}
          disabled={robotState === "idle" || robotState === "completed"}
          className="cursor-pointer"
        >
          <StopCircle className="w-4 h-4 mr-2 text-red-600" />
          <span className="text-lg">Stop Robot</span>
        </DropdownMenuItem>
      </DropdownMenuContent>
    </DropdownMenu>
  );
}