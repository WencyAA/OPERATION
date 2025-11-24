import { Card, CardContent, CardHeader, CardTitle } from "./ui/card";
import { Badge } from "./ui/badge";
import { Button } from "./ui/button";
import { AlertTriangle, CheckCircle } from "lucide-react";
import { ScrollArea } from "./ui/scroll-area";

export function AlertPanel({ alerts, onResolve, drawerStates }) {
  const activeAlerts = alerts.filter(a => a.status === "issue");

  return (
    <Card className="w-full">
      <CardHeader className="pb-3 bg-100-50 border-b">
        <CardTitle className="flex items-center gap-2 text-3xl">
          <AlertTriangle className="w-5 h-5" />
          Alerts
          {activeAlerts.length > 0 && (
            <Badge variant="destructive" className="ml-auto text-base">
              {activeAlerts.length}
            </Badge>
          )}
        </CardTitle>
      </CardHeader>
      <CardContent className="pt-4">
        <ScrollArea className="h-full">
          <div className="space-y-3">
            {alerts.length === 0 ? (
              <div className="text-center text-gray-500 py-8 text-xl">
                <CheckCircle className="w-8 h-8 mx-auto mb-2 text-green-500" />
                <p className="text-sm">No alerts</p>
              </div>
            ) : (
              alerts.map((alert) => (
                <div
                  key={alert.id}
                  className={`p-3 rounded-lg border-2 ${
                    alert.status === "issue"
                      ? "border-red-200 bg-red-50"
                      : "border-green-200 bg-green-50 opacity-60"
                  }`}
                >
                  <div className="flex items-start justify-between mb-2 ">
                    <div className="flex-1 ">
                      <div className="flex items-center gap-2 mb-1 ">
                        <Badge
                          variant="outline"
                          className={
                            alert.status === "issue"
                              ? "bg-red-100 text-red-700 border-red-300 text-lg"
                              : "bg-green-100 text-green-700 border-green-300"
                          }
                        >
                          {alert.status === "issue" ? "Issue" : "Resolved"}
                        </Badge>
                        <span className="text-lg text-gray-500">{alert.timestamp}</span>
                      </div>
                      <p className="text-xl">{alert.message}</p>
                    </div>
                  </div>
                  
                  {alert.status === "issue" && (
                    <div className="flex gap-2 mt-2 ">
                      <Button
                        size="sm"
                        variant="outline"
                        className="w-full text-lg"
                        onClick={() => onResolve(alert.id, alert.drawer)}
                      >
                        <CheckCircle className="w-5 h-5 mr-1 " />
                        Resolve
                      </Button>
                    </div>
                  )}
                </div>
              ))
            )}
          </div>
        </ScrollArea>
      </CardContent>
    </Card>
  );
}