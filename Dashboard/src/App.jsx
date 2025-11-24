import { useState } from "react";
import { Header } from "./components/Header";
import { Dashboard } from "./components/Dashboard";
import { Settings } from "./components/Settings";
import { Help } from "./components/Help";
import { ReportError } from "./components/ReportError";
import { Toaster } from "./components/ui/sonner";

export default function App() {
  const [activeTab, setActiveTab] = useState("dashboard");
  const [currentLocation, setCurrentLocation] = useState("location1");

  const renderContent = () => {
    switch (activeTab) {
      case "dashboard":
        return <Dashboard location={currentLocation} />;
      case "help":
        return <Help location={currentLocation} />;
      case "report":
        return <ReportError location={currentLocation} />;
      case "settings":
        return <Settings />;
      default:
        return <Dashboard location={currentLocation} />;
    }
  };

  return (
    <div className="h-screen bg-gray-50 flex flex-col overflow-hidden">
      <Header 
        activeTab={activeTab} 
        onTabChange={setActiveTab}
        currentLocation={currentLocation}
        onLocationChange={setCurrentLocation}
      />
      <div className="flex-1 overflow-auto">
        {renderContent()}
      </div>
      <Toaster />
    </div>
  );
}
