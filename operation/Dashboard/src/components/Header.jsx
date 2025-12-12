import { Bot, LayoutDashboard, HelpCircle, AlertTriangle, Settings, MapPin } from "lucide-react";
import { Button } from "./ui/button";
import logoImage from "../assets/logo.png"; 

export function Header({ activeTab, onTabChange, currentLocation, onLocationChange }) {
  const navItems = [
    { id: "dashboard", label: "Dashboard", icon: LayoutDashboard },
    { id: "help", label: "Help", icon: HelpCircle },
    { id: "report", label: "Report Error", icon: AlertTriangle },
    { id: "settings", label: "Settings", icon: Settings },
  ];

  const locations = [
    { id: "location1", name: "Boston Logan Airport", channel: "support-location1" },
    { id: "location2", name: "New York JFK Airport", channel: "support-location2" },
    { id: "location3", name: "Chicago O'Hare Airport", channel: "support-location3" },
  ];

  const currentLocationData = locations.find(loc => loc.id === currentLocation);

  return (
    <header className="bg-white border-b border-gray-200 px-8 py-4">
      <div className="flex items-center justify-between gap-6">
        <div className="flex items-center gap-6">
          <div className="flex items-center space-x-3">
          
            <div className="w-10 h-10 rounded-full flex items-center justify-center overflow-hidden">
              <img 
                src={logoImage} 
                alt="Robot Logo" 
                className="w-full h-full object-cover"
              />
            </div>
            <h1 className="text-5xl font-bold text-gray-900">Robo status</h1>
          </div>
          
          <div className="flex items-center gap-3">
            <div className="relative inline-block">
              <MapPin className="w-4 h-4 absolute left-3 top-1/2 -translate-y-1/2 pointer-events-none text-blue-600 z-10" />
              <select
                value={currentLocation}
                onChange={(e) => onLocationChange(e.target.value)}
                className="flex items-center gap-2 text-gray-700 bg-blue-100 pl-10 pr-4 py-2 rounded-lg text-lg cursor-pointer border-2 border-blue-300 hover:bg-blue-200 hover:border-blue-400 transition-all appearance-none font-medium focus:outline-none focus:ring-2 focus:ring-blue-500"
                style={{ minWidth: '280px' }}
              >
                {locations.map((loc) => (
                  <option key={loc.id} value={loc.id}>
                    {loc.name}
                  </option>
                ))}
              </select>
              <div className="absolute right-3 top-1/2 -translate-y-1/2 pointer-events-none">
                <svg className="w-4 h-4 text-blue-600" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                  <path strokeLinecap="round" strokeLinejoin="round" strokeWidth={2} d="M19 9l-7 7-7-7" />
                </svg>
              </div>
            </div>
          </div>
        </div>
        
        <nav className="flex gap-2">
          {navItems.map((item) => {
            const Icon = item.icon;
            const isActive = activeTab === item.id;
            return (
              <button
                key={item.id}
                onClick={() => onTabChange(item.id)}
                className={`
                  flex flex-col items-center justify-center gap-3 
                   px-5 py-5 rounded-3xl m-0.5
                  border-2 transition-all duration-200 
                  hover:shadow-lg active:scale-95
                  ${isActive 
                    ? 'bg-blue-300 text-blue-800 border-blue-600 shadow-md' 
                    : 'bg-white text-gray-700 border-gray-200 hover:bg-gray-50 hover:border-gray-300'
                  }
                `}
              >
                <Icon className="w-6 h-6" strokeWidth={2.5} />
              </button>
            );
          })}
        </nav>
      </div>
    </header>
  );
}