import { useState, useEffect, useRef } from "react";
import {
  Card,
  CardContent,
  CardHeader,
  CardTitle,
} from "./ui/card";
import { Button } from "./ui/button";
import { Input } from "./ui/input";
import { ScrollArea } from "./ui/scroll-area";
import {
  Send,
  Bot,
  User,
  MessageSquare,
  Mail,
  Phone,
  MapPin,
  Loader2,
  History,
  X,
  RefreshCw,
} from "lucide-react";
import { toast } from "sonner";

export function Help({ location }) {
  const [messages, setMessages] = useState([]);
  const [inputMessage, setInputMessage] = useState("");
  const [ws, setWs] = useState(null);
  
  //crete a unique clientId per location, stored in localStorage    
  const [clientId] = useState(() => {
    const storageKey = `clientId_${location}`;
    const stored = localStorage.getItem(storageKey);
    if (stored) {
      console.log(`📋 Using existing clientId for ${location}:`, stored);
      return stored;
    }
    const newId = `${location}_${Math.random().toString(36).substr(2, 9)}`;
    localStorage.setItem(storageKey, newId);
    console.log(`✨ Created new clientId for ${location}:`, newId);
    return newId;
  });

  const [isConnected, setIsConnected] = useState(false);
  const [showHistory, setShowHistory] = useState(false);
  const [historyMessages, setHistoryMessages] = useState([]);
  const [isLoadingHistory, setIsLoadingHistory] = useState(false);
  const messagesEndRef = useRef(null);

  const quickActions = [
    {
      label: "How to start robot?",
      query: "How do I start the robot?",
    },
    {
      label: "Drawer maintenance",
      query: "How do I maintain the drawers?",
    },
    {
      label: "Alert troubleshooting",
      query: "What do the alerts mean?",
    },
    {
      label: "System status",
      query: "How can I check system status?",
    },
  ];

  const locationNames = {
    location1: "Boston Logan Airport",
    location2: "New York JFK Airport",
    location3: "Chicago O'Hare Airport"
  };

  // load chat history from backend
  const loadChatHistory = async () => {
    setIsLoadingHistory(true);
    try {
      console.log(`📥 Loading chat history for ${location} with clientId: ${clientId}`);
      
      const response = await fetch(
        `http://localhost:3001/api/chat/messages?clientId=${clientId}&location=${location}&limit=100`
      );
      
      if (!response.ok) {
        throw new Error('Failed to load chat history');
      }

      const data = await response.json();
      console.log('📥 Received chat history:', data);
      
      if (data.messages && data.messages.length > 0) {
        const formattedMessages = data.messages.map(msg => ({
          id: msg.id,
          text: msg.message,
          sender: msg.sender,
          timestamp: new Date(msg.timestamp).toLocaleString(),
          rawTimestamp: msg.timestamp
        }));
        
        setHistoryMessages(formattedMessages);
        console.log(`✅ Loaded ${formattedMessages.length} messages for ${location} (${formattedMessages.filter(m => m.sender === 'user').length} user, ${formattedMessages.filter(m => m.sender === 'bot').length} bot)`);
      } else {
        setHistoryMessages([]);
        console.log(`📭 No chat history found for ${location}`);
      }
    } catch (error) {
      console.error('Error loading chat history:', error);
      toast.error("Failed to load chat history");
      setHistoryMessages([]);
    } finally {
      setIsLoadingHistory(false);
    }
  };

  // initialize chat with welcome message
  const initializeChat = () => {
    setMessages([{
      id: Date.now(),
      text: `Hello! I'm the Support Assistant for ${locationNames[location]}. How can I help you today?`,
      sender: "bot",
      timestamp: new Date().toLocaleTimeString([], {
        hour: "2-digit",
        minute: "2-digit",
      }),
    }]);
  };

  // WebSocket connection
  useEffect(() => {
    const connectWebSocket = () => {
      const websocket = new WebSocket('ws://localhost:3001');
      
      websocket.onopen = () => {
        console.log('WebSocket connected');
        setIsConnected(true);
        setWs(websocket);
      };

      websocket.onmessage = (event) => {
        try {
          const data = JSON.parse(event.data);
          console.log('Received WebSocket message:', data);
          
          // only this location
          if (data.location && data.location !== location) {
            console.log(`⏭️  Ignoring message from different location: ${data.location} (current: ${location})`);
            return;
          }
          
          // only for this clientId or general messages
          if (data.clientId && data.clientId !== clientId && data.clientId !== 'slack-support') {
            console.log(`⏭️  Ignoring message for different client: ${data.clientId} (current: ${clientId})`);
            return;
          }
          
          if (data.type === 'message' || data.message) {
            const newMessage = {
              id: data.id || Date.now(),
              text: data.message || data.text,
              sender: data.sender || 'bot',
              timestamp: new Date().toLocaleTimeString([], {
                hour: "2-digit",
                minute: "2-digit",
              }),
            };
            
            setMessages(prev => {
              const exists = prev.some(m => m.id === newMessage.id);
              if (exists) return prev;
              return [...prev, newMessage];
            });
          }
        } catch (error) {
          console.error('Error parsing WebSocket message:', error);
        }
      };

      websocket.onclose = () => {
        console.log('WebSocket disconnected');
        setIsConnected(false);
        setWs(null);
        setTimeout(connectWebSocket, 3000);
      };

      websocket.onerror = (error) => {
        console.error('WebSocket error:', error);
        setIsConnected(false);
      };
    };

    connectWebSocket();

    return () => {
      if (ws) {
        ws.close();
      }
    };
  }, [location, clientId]);

  // if location changes, reinitialize chat
  useEffect(() => {
    console.log(`🔄 Location changed to ${location}, reinitializing chat`);
    initializeChat();
    setShowHistory(false);
    setHistoryMessages([]);
  }, [location]);

  // Auto-scroll to bottom
  useEffect(() => {
    messagesEndRef.current?.scrollIntoView({ behavior: 'smooth' });
  }, [messages]);

  const handleSendMessage = async () => {
    if (!inputMessage.trim()) return;

    const messageText = inputMessage.trim();
    const newUserMessage = {
      id: Date.now(),
      text: messageText,
      sender: "user",
      timestamp: new Date().toLocaleTimeString([], {
        hour: "2-digit",
        minute: "2-digit",
      }),
    };

    setMessages(prev => [...prev, newUserMessage]);
    setInputMessage("");

    try {
      console.log(`📤 Sending message to ${location} with clientId: ${clientId}`);
      
      const response = await fetch('http://localhost:3001/api/chat/messages', {
        method: 'POST',
        headers: {
          'Content-Type': 'application/json',
        },
        body: JSON.stringify({
          message: messageText,
          clientId: clientId,
          sender: 'user',
          location: location
        })
      });

      if (!response.ok) {
        throw new Error('Failed to send message');
      }

      if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send(JSON.stringify({
          type: 'message',
          message: messageText,
          clientId: clientId,
          sender: 'user',
          location: location
        }));
      }

      toast.success(`Message sent to ${locationNames[location]} support team`);
    } catch (error) {
      console.error('Error sending message:', error);
      toast.error("Failed to send message");
    }
  };

  const handleQuickAction = (query) => {
    setInputMessage(query);
  };

  const handleViewHistory = async () => {
    setShowHistory(true);
    // this is refrshing history each time
    await loadChatHistory();
  };

  const handleRestoreFromHistory = () => {
    if (historyMessages.length > 0) {
      const formattedForChat = historyMessages.map(msg => ({
        ...msg,
        timestamp: new Date(msg.rawTimestamp).toLocaleTimeString([], {
          hour: "2-digit",
          minute: "2-digit",
        }),
      }));
      setMessages(formattedForChat);
      setShowHistory(false);
      toast.success("Chat history restored");
    }
  };

  return (
    <div className="p-8 bg-blue-50 h-full">
      <div className="w-full px-4">
        <div className="flex items-center gap-3 mb-6">
          <h2 className="text-3xl">Help & Support</h2>
          
        </div>

        <div className="grid grid-cols-1 lg:grid-cols-2 gap-8">
          {/* Left Side - Chat Box */}
          <Card className="h-[700px] flex flex-col">
            <CardHeader className="bg-blue-00 border-b">
              <CardTitle className="flex items-center gap-2 text-2xl">
                <MessageSquare className="w-5 h-5" />
                Live Support Chat
                <Button
                  variant="outline"
                  size="sm"
                  onClick={handleViewHistory}
                  className="ml-auto text-lg"
                >
                  <History className="w-4 h-4 mr-2 text-2xl" />
                  View History
                </Button>
                <div className={`w-3 h-3 rounded-full ${isConnected ? 'bg-green-500' : 'bg-red-500'}`} 
                     title={isConnected ? 'Connected' : 'Disconnected'} />
              </CardTitle>
              <p className="text-xl text-gray-600 mt-1">
                Send messages directly to {locationNames[location]} support team via Slack
                {isConnected ? ' (Connected)' : ' (Connecting...)'}
              </p>
            </CardHeader>
            <CardContent className="flex-1 flex flex-col p-0 overflow-hidden"> 
              {/* Messages Area */}
              <ScrollArea className="flex-1 h-0">  
                <div className="space-y-4 p-4">
                  {messages.map((message) => (
                    <div
                      key={message.id}
                      className={`flex gap-3 ${
                        message.sender === "user"
                          ? "flex-row-reverse"
                          : ""
                      }`}
                    >
                      <div
                        className={`w-20 h-20 rounded-full flex items-center justify-center flex-shrink-0 ${
                          message.sender === "user"
                            ? "bg-gray-600"
                            : "bg-green-500"
                        }`}
                      >
                        {message.sender === "user" ? (
                          <User className="w-10 h-10 text-white" />
                        ) : (
                          <Bot className="w-10 h-10 text-white" />
                        )}
                      </div>
                      <div
                        className={`flex-1 ${message.sender === "user" ? "text-right" : ""}`}
                      >
                        <div
                          className={`inline-block max-w-md p-3 rounded-lg text-xl ${
                            message.sender === "user"
                              ? "bg-gray-600 text-white"
                              : "bg-gray-100 text-gray-900"
                          }`}
                        >
                          {message.text}
                        </div>
                        <div className="text-ml text-gray-500 mt-1">
                          {message.timestamp}
                        </div>
                      </div>
                    </div>
                  ))}
                  <div ref={messagesEndRef} />
                </div>
              </ScrollArea>

              

              {/* Input Area */}
              <div className="p-6 border-t bg-white">
                <div className="flex gap-3">
                  <Input
                    placeholder="Type your message..."
                    value={inputMessage}
                    onChange={(e) => setInputMessage(e.target.value)}
                    onKeyPress={(e) => e.key === "Enter" && handleSendMessage()}
                    className="flex-1 h-12 text-lg px-4 placeholder:text-xl"
                  />
                  <Button
                    onClick={handleSendMessage}
                    className="bg-gray-600 hover:bg-gray-700 h-12 w-12"
                  >
                    <Send className="w-5 h-5" />
                  </Button>
                </div>
              </div>
            </CardContent>
          </Card>

          {/* Right Side - Contact Information & History */}
          <div className="space-y-6">
            {/* Contact Information Card */}
            <Card>
              <CardHeader>
                <CardTitle className="text-2xl">Contact Information - {locationNames[location]}</CardTitle>
              </CardHeader>
              <CardContent>
                <div className="space-y-3">
                  <div className="flex items-center gap-3 p-3 bg-gray-50 rounded-lg">
                    <div className="w-10 h-10 bg-gray-600 rounded-lg flex items-center justify-center flex-shrink-0">
                      <Mail className="w-5 h-5 text-white" />
                    </div>
                    <div>
                      <p className="text-lg text-gray-600">
                        Email
                      </p>
                      <p className="text-xl">
                        support@intuitivemotion.com
                      </p>
                    </div>
                  </div>

                  <div className="flex items-center gap-3 p-3 bg-gray-50 rounded-lg">
                    <div className="w-10 h-10 bg-gray-600 rounded-lg flex items-center justify-center flex-shrink-0">
                      <Phone className="w-5 h-5 text-white" />
                    </div>
                    <div>
                      <p className="text-lg text-gray-600">
                        Phone
                      </p>
                      <p className="text-xl">
                        {location === 'location1' && '+1 (617) 123-4567'}
                        {location === 'location2' && '+1 (212) 123-4567'}
                        {location === 'location3' && '+1 (312) 123-4567'}
                      </p>
                    </div>
                  </div>

                 
                </div>
              </CardContent>
            </Card>

            {/* Chat History Card */}
            {showHistory && (
              <Card className="max-h-[500px] flex flex-col">
                <CardHeader className="border-b flex flex-row items-center justify-between py-4">
                  <CardTitle className="text-2xl flex items-center gap-2">
                    <History className="w-5 h-5" />
                    Chat History ({locationNames[location]})
                  </CardTitle>
                  <Button
                    variant="ghost"
                    size="sm"
                    onClick={() => setShowHistory(false)}
                  >
                    <X className="w-4 h-4" />
                  </Button>
                </CardHeader>
                <CardContent className="flex-1 overflow-hidden p-0">
                  <ScrollArea className="h-[300px] p-4">
                    {isLoadingHistory ? (
                      <div className="flex items-center justify-center py-8">
                        <Loader2 className="w-6 h-6 animate-spin text-blue-500" />
                        <span className="ml-2 text-gray-600">Loading history...</span>
                      </div>
                    ) : historyMessages.length > 0 ? (
                      <div className="space-y-3">
                        {historyMessages.map((message) => (
                          <div
                            key={message.id}
                            className={`p-3 rounded-lg ${
                              message.sender === "user"
                                ? "bg-gray-100 ml-8"
                                : "bg-blue-50 mr-8"
                            }`}
                          >
                            <div className="flex items-center gap-2 mb-1">
                              {message.sender === "user" ? (
                                <User className="w-4 h-4 text-gray-600" />
                              ) : (
                                <Bot className="w-4 h-4 text-blue-600" />
                              )}
                              <span className="text-sm font-medium text-gray-700">
                                {message.sender === "user" ? "You" : "Support"}
                              </span>
                              <span className="text-xs text-gray-500 ml-auto">
                                {message.timestamp}
                              </span>
                            </div>
                            <p className="text-base text-gray-800">{message.text}</p>
                          </div>
                        ))}
                      </div>
                    ) : (
                      <div className="text-center py-8 text-gray-500">
                        <History className="w-12 h-12 mx-auto mb-2 opacity-50" />
                        <p>No chat history for {locationNames[location]}</p>
                        <p className="text-sm mt-2">Start a conversation to create history</p>
                      </div>
                    )}
                  </ScrollArea>
                  {historyMessages.length > 0 && (
                    <div className="p-4 border-t bg-gray-50">
                      <Button
                        onClick={handleRestoreFromHistory}
                        className="w-full"
                        variant="outline"
                      >
                        <RefreshCw className="w-4 h-4 mr-2" />
                        Restore History to Chat
                      </Button>
                    </div>
                  )}
                </CardContent>
              </Card>
            )}
          </div>
        </div>
      </div>
    </div>
  );
}