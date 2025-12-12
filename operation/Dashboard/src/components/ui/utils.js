import { clsx } from "clsx";
import { twMerge } from "tailwind-merge";


export function cn(...inputs) {
  return twMerge(clsx(inputs));
}


export const robotColors = {
  running: {
    badge: "bg-green-100 text-green-700",
    solid: "bg-green-500",
    text: "text-green-500",
    border: "border-green-500",
    ring: "border-green-500"
  },
  paused: {
    badge: "bg-yellow-100 text-yellow-700",
    solid: "bg-yellow-500",
    text: "text-yellow-500",
    border: "border-yellow-500",
    ring: "border-yellow-500"
  },
  completed: {
    badge: "bg-blue-100 text-blue-700",
    solid: "bg-blue-500",
    text: "text-blue-500",
    border: "border-blue-500",
    ring: "border-blue-500"
  },
  idle: {
    badge: "bg-gray-100 text-gray-700",
    solid: "bg-gray-400",
    text: "text-gray-400",
    border: "border-gray-400",
    ring: "border-gray-400"
  }
};


export const getRobotColors = (state) => {
  return robotColors[state] || robotColors.idle;
};


export const getRobotStateText = (state) => {
  const stateTexts = {
    running: "Running",
    paused: "Paused",
    completed: "Completed",
    idle: "Idle"
  };
  return stateTexts[state] || "Idle";
};