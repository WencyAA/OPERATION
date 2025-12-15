import { 
  Bot, 
  LayoutDashboard, 
  HelpCircle, 
  AlertTriangle, 
  Settings, 
  MapPin,
  Shield,
  Crown,
  LogOut,
  User
} from "lucide-react";
import { Button } from "./ui/button";
import logoImage from "../assets/logo.png"; 

export function Header({ 
  activeTab, 
  onTabChange, 
  currentLocation, 
  onLocationChange, 
  onLogout,
  onGoToAdminPanel,
  user 
}) {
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

  // Role display helper
  const getRoleDisplay = (role) => {
    switch(role) {
      case 'super_admin': return 'Super Admin';
      case 'company_admin': return 'Company Admin';
      case 'operator': return 'Operator';
      default: return role;
    }
  };

  // Role icon helper
  const getRoleIcon = (role) => {
    switch(role) {
      case 'super_admin': return <Crown className="w-4 h-4 text-purple-600" />;
      case 'company_admin': return <Shield className="w-4 h-4 text-blue-600" />;
      case 'operator': return <User className="w-4 h-4 text-gray-600" />;
      default: return <User className="w-4 h-4 text-gray-600" />;
    }
  };

  // Role badge color helper
  const getRoleBadgeColor = (role) => {
    switch(role) {
      case 'super_admin': return 'bg-purple-100 text-purple-800 border-purple-300';
      case 'company_admin': return 'bg-blue-100 text-blue-800 border-blue-300';
      case 'operator': return 'bg-gray-100 text-gray-800 border-gray-300';
      default: return 'bg-gray-100 text-gray-800 border-gray-300';
    }
  };

  const isAdmin = user?.role === 'super_admin' || user?.role === 'company_admin';

  return (
    <header className="bg-white border-b-2 border-gray-200 px-8 py-4 shadow-sm">
      <div className="flex items-center justify-between gap-6">
        {/* Left Side - Logo, Title, Location */}
        <div className="flex items-center gap-6">
          <div className="flex items-center space-x-3">
            <div className="w-10 h-10 rounded-full flex items-center justify-center overflow-hidden ring-2 ring-gray-200">
              <img 
                src={logoImage} 
                alt="Robot Logo" 
                className="w-full h-full object-cover"
              />
            </div>
            <h1 className="text-5xl font-bold text-gray-900">Robo Status</h1>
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

        {/* Right Side - User Info, Admin Button, Nav */}
        <div className="flex items-center gap-4">
          {/* User Info Card */}
          {user && (
            <div className="flex items-center gap-3 px-4 py-2 bg-gray-50 rounded-lg border-2 border-gray-200">
              <div className="flex flex-col items-end">
                <div className="flex items-center gap-2">
                  <span className="text-sm font-semibold text-gray-900">
                    {user.displayName || user.username}
                  </span>
                  {getRoleIcon(user.role)}
                </div>
                <div className="flex items-center gap-2 mt-1">
                  <span className={`text-xs px-2 py-0.5 rounded-full font-semibold border ${getRoleBadgeColor(user.role)}`}>
                    {getRoleDisplay(user.role)}
                  </span>
                  <span className="text-xs text-gray-500">•</span>
                  <span className="text-xs text-gray-600 font-medium">
                    {user.companyName}
                  </span>
                </div>
              </div>
            </div>
          )}

          {/* Admin Panel Button (for admins only) */}
          {isAdmin && onGoToAdminPanel && (
            <button
              onClick={onGoToAdminPanel}
              className="flex items-center gap-2 px-4 py-2 bg-gray-900 text-white rounded-lg hover:bg-gray-800 transition-all shadow-sm hover:shadow-md active:scale-95 font-medium"
            >
              {user.role === 'super_admin' ? (
                <Crown className="w-4 h-4" />
              ) : (
                <Shield className="w-4 h-4" />
              )}
              <span className="text-sm">Admin Panel</span>
            </button>
          )}
          
          {/* Navigation Buttons */}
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
                  title={item.label}
                >
                  <Icon className="w-6 h-6" strokeWidth={2.5} />
                </button>
              );
            })}

            {/* Logout Button */}
            {onLogout && (
              <button
                onClick={onLogout}
                className="flex flex-col items-center justify-center gap-3 px-5 py-5 rounded-3xl m-0.5 border-2 transition-all duration-200 hover:shadow-lg active:scale-95 bg-red-50 text-red-600 border-red-200 hover:bg-red-100 hover:border-red-300"
                title="Logout"
              >
                <LogOut className="w-6 h-6" strokeWidth={2.5} />
              </button>
            )}
          </nav>
        </div>
      </div>
    </header>
  );
}