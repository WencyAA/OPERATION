import { useState, useEffect } from "react";
import { Header } from "./components/Header";
import { Dashboard } from "./components/Dashboard";
import { Settings } from "./components/Settings";
import { Help } from "./components/Help";
import { ReportError } from "./components/ReportError";
import { Login } from "./components/Login";
import { AdminPanel } from "./components/AdminPanel";
import { Toaster } from "./components/ui/sonner";
import { toast } from "sonner";

const API_BASE = import.meta.env.VITE_API_URL || 'http://localhost:3002';

export default function App() {
  const [activeTab, setActiveTab] = useState("dashboard");
  const [currentLocation, setCurrentLocation] = useState("location1");
  const [isAuthenticated, setIsAuthenticated] = useState(false);
  const [user, setUser] = useState(null);
  const [loading, setLoading] = useState(true);
  const [showAdminPanel, setShowAdminPanel] = useState(false);

  useEffect(() => {
    checkAuth();
  }, []);

  const checkAuth = async () => {
    const token = localStorage.getItem('authToken');
    const savedUser = localStorage.getItem('user');

    if (!token || !savedUser) {
      setLoading(false);
      return;
    }

    try {
      const response = await fetch(`${API_BASE}/api/auth/verify`, {
        method: 'POST',
        headers: {
          'Authorization': `Bearer ${token}`,
          'Content-Type': 'application/json'
        }
      });

      if (response.ok) {
        const data = await response.json();
        if (data.valid) {
          setUser(data.user);
          setIsAuthenticated(true);
        
          if (data.user.role === 'super_admin' || data.user.role === 'company_admin') {
            setShowAdminPanel(true);
          }
        } else {
          handleLogout(false);
        }
      } else {
        handleLogout(false);
      }
    } catch (error) {
      console.error('Auth check failed:', error);
      handleLogout(false);
    } finally {
      setLoading(false);
    }
  };

  const handleLogin = (userData, token) => {
    setUser(userData);
    setIsAuthenticated(true);
  
    if (userData.role === 'super_admin' || userData.role === 'company_admin') {
      setShowAdminPanel(true);
    }
    toast.success(`Welcome back, ${userData.displayName || userData.username}!`);
  };

  const handleLogout = async (showToast = true) => {
    try {
      const token = localStorage.getItem('authToken');
      if (token) {
        await fetch(`${API_BASE}/api/auth/logout`, {
          method: 'POST',
          headers: {
            'Authorization': `Bearer ${token}`,
            'Content-Type': 'application/json'
          }
        });
      }
    } catch (error) {
      console.error('Logout error:', error);
    }

    localStorage.removeItem('authToken');
    localStorage.removeItem('user');
    setIsAuthenticated(false);
    setUser(null);
    setActiveTab("dashboard");
    setShowAdminPanel(false);
    
    if (showToast) {
      toast.info("Logged out successfully");
    }
  };

 
  if (loading) {
    return (
      <div className="h-screen w-full bg-gray-50 flex items-center justify-center">
        <div className="text-center">
          <div className="w-16 h-16 border-4 border-gray-300 border-t-gray-900 rounded-full animate-spin mx-auto mb-4"></div>
          <p className="text-gray-600">Loading...</p>
        </div>
      </div>
    );
  }


  if (!isAuthenticated) {
    return (
      <>
        <Login onLogin={handleLogin} />
        <Toaster />
      </>
    );
  }

 
  const isAdmin = user.role === 'super_admin' || user.role === 'company_admin';

  
  if (isAdmin && showAdminPanel) {
    return (
      <>
        <AdminPanel 
          user={user} 
          onLogout={() => handleLogout(true)}
          onGoToDashboard={() => {
            setShowAdminPanel(false); 
            toast.info("Switched to Dashboard");
          }}
        />
        <Toaster />
      </>
    );
  }

  
  const renderContent = () => {
    switch (activeTab) {
      case "dashboard":
        return <Dashboard location={currentLocation} />;
      case "help":
        return <Help location={currentLocation} />;
      case "report":
        return <ReportError location={currentLocation} />;
      case "settings":
        return <Settings onLogout={() => handleLogout(true)} user={user} />;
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
        onLogout={() => handleLogout(true)}
        onGoToAdminPanel={isAdmin ? () => {
          setShowAdminPanel(true); 
          toast.info("Switched to Admin Panel");
        } : undefined} 
        user={user}
      />
      <div className="flex-1 overflow-auto">
        {renderContent()}
      </div>
      <Toaster />
    </div>
  );
}