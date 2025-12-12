import { getRobotColors, getRobotStateText } from "./ui/utils";

export function RobotStatusDisplay({ robotState }) {
  const colors = getRobotColors(robotState);

  return (
    <div className="flex items-center gap-2">
      <span className="text-xl text-gray-500">Current Status:</span>
      <span className={`text-xl font-medium px-2 py-1 rounded ${colors.badge}`}>
        <span className="capitalize text-xl ">{getRobotStateText(robotState)}</span>
      </span>
    </div>
  );
}