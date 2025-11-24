import { useState } from "react";
import { Card, CardContent, CardHeader, CardTitle } from "./ui/card";
import { Button } from "./ui/button";
import { Input } from "./ui/input";
import { Label } from "./ui/label";
import { Switch } from "./ui/switch";
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "./ui/select";
import { Separator } from "./ui/separator";
import { Settings as SettingsIcon, Wifi, Save } from "lucide-react";
import { toast } from "sonner";

export function Settings() {
  const [settings, setSettings] = useState({
    robotName: "Robo-01",
    location: "Boston Logan Airport",
    emailNotifications: true,
    pushNotifications: false,
    alertSounds: true,
    autoRestart: false,
    language: "en",
    timezone: "EST",
    theme: "light",
    refreshRate: "5",
  });

  const handleSave = () => {
    toast.success("Settings saved successfully");
  };

  const handleReset = () => {
    setSettings({
      robotName: "Robo-01",
      location: "Boston Logan Airport",
      emailNotifications: true,
      pushNotifications: false,
      alertSounds: true,
      autoRestart: false,
      language: "en",
      timezone: "EST",
      theme: "light",
      refreshRate: "5",
    });
    toast.info("Settings reset to defaults");
  };

  return (
<div className="p-8 bg-gray-100 h-full">
  <div className="w-full px-4">
    <h2 className="mb-6 text-3xl font-bold">Settings</h2>
    
    <div className="grid grid-cols-1 lg:grid-cols-2 gap-8">
      {/* Left Side - Main Settings */}
      <div className="space-y-6">
        {/* General Settings */}
        <Card>
          <CardHeader className="bg-gray-50 border-b">
            <CardTitle className="flex items-center gap-2 text-2xl">
              <SettingsIcon className="w-6 h-6" />
              General Settings
            </CardTitle>
          </CardHeader>
          <CardContent className="pt-6 space-y-6">
            <div className="space-y-2">
              <Label htmlFor="robotName" className="text-lg">Robot Name</Label>
              <Input
                id="robotName"
                value={settings.robotName}
                onChange={(e) => setSettings({ ...settings, robotName: e.target.value })}
                className="h-12 text-lg"
              />
            </div>

            <div className="space-y-2">
              <Label htmlFor="location" className="text-lg">Location</Label>
              <Input
                id="location"
                value={settings.location}
                onChange={(e) => setSettings({ ...settings, location: e.target.value })}
                className="h-12 text-lg"
              />
            </div>

            <div className="grid grid-cols-2 gap-4">
              <div className="space-y-2">
                <Label htmlFor="language" className="text-lg">Language</Label>
                <Select value={settings.language} onValueChange={(value) => setSettings({ ...settings, language: value })}>
                  <SelectTrigger className="h-12 text-lg">
                    <SelectValue />
                  </SelectTrigger>
                  <SelectContent>
                    <SelectItem value="en" className="text-lg">English</SelectItem>
                    <SelectItem value="id" className="text-lg">Bahasa Indonesia</SelectItem>
                    <SelectItem value="es" className="text-lg">Español</SelectItem>
                    <SelectItem value="fr" className="text-lg">Français</SelectItem>
                  </SelectContent>
                </Select>
              </div>

              <div className="space-y-2">
                <Label htmlFor="timezone" className="text-lg">Timezone</Label>
                <Select value={settings.timezone} onValueChange={(value) => setSettings({ ...settings, timezone: value })}>
                  <SelectTrigger className="h-12 text-lg">
                    <SelectValue />
                  </SelectTrigger>
                  <SelectContent>
                    <SelectItem value="EST" className="text-lg">EST (UTC-5)</SelectItem>
                    <SelectItem value="PST" className="text-lg">PST (UTC-8)</SelectItem>
                    <SelectItem value="GMT" className="text-lg">GMT (UTC+0)</SelectItem>
                    <SelectItem value="JST" className="text-lg">JST (UTC+9)</SelectItem>
                  </SelectContent>
                </Select>
              </div>
            </div>
          </CardContent>
        </Card>
      </div>

      {/* Right Side - System Settings */}
      <div className="space-y-6">
        {/* System Settings */}
        <Card>
          <CardHeader className="bg-gray-50 border-b">
            <CardTitle className="flex items-center gap-2 text-2xl">
              <Wifi className="w-6 h-6" />
              System Settings
            </CardTitle>
          </CardHeader>
          <CardContent className="pt-6 space-y-6">
            <div className="flex items-center justify-between">
              <div className="space-y-0.5">
                <Label className="text-lg">Auto-Restart on Error</Label>
                <p className="text-base text-gray-500">Automatically restart robot after errors</p>
              </div>
              <Switch
                checked={settings.autoRestart}
                onCheckedChange={(checked) => setSettings({ ...settings, autoRestart: checked })}
                className="scale-125"
              />
            </div>

            <Separator />

            <div className="space-y-2">
              <Label htmlFor="refreshRate" className="text-lg">Dashboard Refresh Rate (seconds)</Label>
              <Select value={settings.refreshRate} onValueChange={(value) => setSettings({ ...settings, refreshRate: value })}>
                <SelectTrigger className="h-12 text-lg">
                  <SelectValue />
                </SelectTrigger>
                <SelectContent>
                  <SelectItem value="1" className="text-lg">1 second</SelectItem>
                  <SelectItem value="5" className="text-lg">5 seconds</SelectItem>
                  <SelectItem value="10" className="text-lg">10 seconds</SelectItem>
                  <SelectItem value="30" className="text-lg">30 seconds</SelectItem>
                  <SelectItem value="60" className="text-lg">60 seconds</SelectItem>
                </SelectContent>
              </Select>
            </div>
          </CardContent>
        </Card>
      </div>
    </div>

    {/* Action Buttons - Full Width at Bottom */}
    <div className="flex gap-3 mt-8 px-4">
      <Button onClick={handleSave} className="flex-1 bg-gray-600 hover:bg-gray-700 h-12 text-lg">
        <Save className="w-5 h-5 mr-2" />
        Save Changes
      </Button>
     
    </div>
  </div>
</div>
  );
}