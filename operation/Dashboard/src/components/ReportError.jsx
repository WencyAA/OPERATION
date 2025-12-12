import { useState, useEffect } from "react";
import { Card, CardContent, CardHeader, CardTitle } from "./ui/card";
import { Button } from "./ui/button";
import { Input } from "./ui/input";
import { Textarea } from "./ui/textarea";
import { Label } from "./ui/label";
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "./ui/select";
import { Badge } from "./ui/badge";
import { AlertTriangle, Upload, X } from "lucide-react";
import { toast } from "sonner";
import { API_ENDPOINTS, buildUrl } from "../api";

export function ReportError({ location }) {
  const [formData, setFormData] = useState({
    title: "",
    category: "",
    description: "",
    priority: "",
    email: "",
  });
  const [attachments, setAttachments] = useState([]);
  const [recentReports, setRecentReports] = useState([]);
  const [loading, setLoading] = useState(false);

  // Load recent reports on component mount
  useEffect(() => {
    const loadRecentReports = async () => {
      try {
        setLoading(true);
        const url = buildUrl(API_ENDPOINTS.ERROR_REPORTS, { limit: 5 });
        const response = await fetch(url);
        if (response.ok) {
          const data = await response.json();
          setRecentReports(data.reports || []);
        }
      } catch (error) {
        console.error('Error loading recent reports:', error);
      } finally {
        setLoading(false);
      }
    };

    loadRecentReports();
  }, []);

  const handleInputChange = (field, value) => {
    setFormData({ ...formData, [field]: value });
  };

  const handleSubmit = async (e) => {
    e.preventDefault();
    
    console.log('📍 Submitting error report to location:', location);
    
    // Validate form
    if (!formData.title || !formData.category || !formData.description || !formData.priority) {
      toast.error("Please fill in all required fields");
      return;
    }

    try {
      // Create FormData for file uploads
      const submitData = new FormData();
      submitData.append('title', formData.title);
      submitData.append('category', formData.category);
      submitData.append('description', formData.description);
      submitData.append('priority', formData.priority);
      submitData.append('email', formData.email);
      submitData.append('location', location);

      // Add file attachments
      const fileInput = document.getElementById('file-upload');
      if (fileInput.files.length > 0) {
        Array.from(fileInput.files).forEach(file => {
          submitData.append('attachments', file);
        });
      }

      const response = await fetch(API_ENDPOINTS.ERROR_REPORTS, {
        method: 'POST',
        body: submitData
      });

      if (!response.ok) {
        const errorData = await response.json();
        throw new Error(errorData.error || 'Failed to submit report');
      }

      const result = await response.json();
      
      // Add to recent reports
      const newReport = {
        id: result.id,
        title: formData.title,
        category: formData.category,
        status: "pending",
        date: new Date().toISOString().split('T')[0]
      };
      setRecentReports([newReport, ...recentReports]);

      toast.success("Error report submitted successfully");
      
      // Reset form
      setFormData({
        title: "",
        category: "",
        description: "",
        priority: "",
        email: "",
      });
      setAttachments([]);
      
      // Reset file input
      if (fileInput) {
        fileInput.value = '';
      }
    } catch (error) {
      console.error('Error submitting report:', error);
      toast.error(error.message || "Failed to submit error report");
    }
  };

  const handleFileUpload = (e) => {
    const files = e.target.files;
    if (files) {
      const fileNames = Array.from(files).map(file => file.name);
      setAttachments([...attachments, ...fileNames]);
      toast.success(`${fileNames.length} file(s) attached`);
    }
  };

  const removeAttachment = (index) => {
    setAttachments(attachments.filter((_, i) => i !== index));
  };

  const getStatusColor = (status) => {
    switch (status) {
      case "resolved":
        return "bg-green-500";
      case "investigating":
        return "bg-yellow-500";
      default:
        return "bg-gray-500";
    }
  };

  return (
    <div className="p-8 bg-blue-50 h-full">
      <div className="w-full px-4">
        <h2 className="mb-6 text-3xl">Report Error</h2>
        
        <div className="grid grid-cols-1 lg:grid-cols-2 gap-8">
          {/* Left Side - Error Report Form */}
          <Card>
            <CardHeader className="bg-gray-0 border-b">
              <CardTitle className="flex items-center gap-2 text-2xl">
                <AlertTriangle className="w-5 h-5" />
                Submit Error Report
              </CardTitle>
              <p className="text-lg text-gray-600 mt-1">
                Please provide detailed information about the issue you're experiencing
              </p>
            </CardHeader>
            <CardContent className="pt-6">
              <form onSubmit={handleSubmit} className="space-y-6">
                {/* Title */}
                <div className="space-y-2">
                  <Label htmlFor="title" className="text-xl">Error Title *</Label>
                  <Input
                    id="title"
                    placeholder="Brief description of the error"
                    value={formData.title}
                    onChange={(e) => handleInputChange("title", e.target.value)}
                    required
                    className="flex-1 h-10 text-lg px-4 placeholder:text-lg"
                  />
                </div>

                {/* Category and Priority */}
                <div className="grid grid-cols-2 gap-4">
                  <div className="space-y-2">
                    <Label htmlFor="category" className="text-xl">Category *</Label>
                    <Select value={formData.category} onValueChange={(value) => handleInputChange("category", value)}>
                      <SelectTrigger className="h-12 text-lg">
                        <SelectValue placeholder="Select category" className="text-lg" />
                      </SelectTrigger>
                      <SelectContent>
                        <SelectItem value="robot" className="text-lg">Robot Issue</SelectItem>
                        <SelectItem value="drawer" className="text-lg">Drawer Problem</SelectItem>
                        <SelectItem value="software" className="text-lg">Software Bug</SelectItem>
                        <SelectItem value="hardware" className="text-lg">Hardware Malfunction</SelectItem>
                        <SelectItem value="network" className="text-lg">Network/Connectivity</SelectItem>
                        <SelectItem value="other" className="text-lg">Other</SelectItem>
                      </SelectContent>
                    </Select>
                  </div>

                  <div className="space-y-2">
                    <Label htmlFor="priority" className="text-xl">Priority *</Label>
                    <Select value={formData.priority} onValueChange={(value) => handleInputChange("priority", value)}>
                      <SelectTrigger className="h-12 text-lg">
                        <SelectValue placeholder="Select priority" className="text-lg" />
                      </SelectTrigger>
                      <SelectContent>
                        <SelectItem value="normal" className="text-lg">Normal</SelectItem>
                        <SelectItem value="urgent" className="text-lg">Urgent</SelectItem>
                      </SelectContent>
                    </Select>
                  </div>
                </div>

                {/* Description */}
                <div className="space-y-2">
                  <Label htmlFor="description" className="text-xl">Detailed Description *</Label>
                  <Textarea
                    id="description"
                    placeholder="Please describe the error in detail. Include steps to reproduce, error messages, and any relevant context..."
                    value={formData.description}
                    onChange={(e) => handleInputChange("description", e.target.value)}
                    rows={6}
                    required
                    className="flex-1 text-lg px-4 placeholder:text-lg"
                  />
                </div>

                {/* File Attachments */}
                <div className="space-y-2">
                  <Label className="text-xl">Attachments (Optional)</Label>
                  <div className="border-2 border-dashed border-gray-300 rounded-lg p-6 text-center hover:border-gray-400 transition-colors">
                    <input     
                      type="file"
                      id="file-upload"
                      multiple
                      onChange={handleFileUpload}
                      className="hidden"
                    />
                    <label htmlFor="file-upload" className="cursor-pointer">
                      <Upload className="w-8 h-8 mx-auto mb-2 text-gray-400" />
                      <p className="text-base text-gray-600">Click to upload screenshots or logs</p>
                      <p className="text-sm text-gray-500 mt-1">PNG, JPG, PDF up to 10MB</p>
                    </label>
                  </div>

                  {attachments.length > 0 && (
                    <div className="space-y-2 mt-3">
                      {attachments.map((file, index) => (
                        <div key={index} className="flex items-center justify-between p-2 bg-gray-50 rounded">
                          <span className="text-sm text-gray-700">{file}</span>
                          <button
                            type="button"
                            onClick={() => removeAttachment(index)}
                            className="text-gray-400 hover:text-red-500"
                          >
                            <X className="w-4 h-4" />
                          </button>
                        </div>
                      ))}
                    </div>
                  )}
                </div>

                {/* Submit Button */}
                <div className="flex gap-5">
                  <Button type="submit" size="lg" className="flex-1 bg-gray-600 hover:bg-gray-700 text-xl">
                    Submit Report
                  </Button>
                </div>
              </form>
            </CardContent>
          </Card>

          {/* Right Side - Recent Reports */}
          <div className="space-y-6">
            <Card>
              <CardHeader>
                <CardTitle className="text-2xl">Recent Reports</CardTitle>
              </CardHeader>
              <CardContent className="space-y-3">
                {recentReports.map((report) => (
                  <div key={report.id} className="p-3 border rounded-lg hover:bg-gray-50 transition-colors">
                    <div className="flex items-start justify-between mb-2">
                      <h4 className="text-xl font-medium line-clamp-2">{report.title}</h4>
                    </div>
                    <div className="flex items-center gap-5 text-xl text-gray-600">
                      <div className="flex items-center gap-2 text-xs">
                        <Badge variant="outline" className="text-lg w-24 inline-flex items-center justify-center">
                          {report.category}
                        </Badge>
                        <Badge className={`${getStatusColor(report.status)} text-white text-base w-28 inline-flex items-center justify-center`}>
                          {report.status}
                        </Badge>
                      </div>
                    </div>
                    <p className="text-lg text-gray-500 mt-2">{report.date}</p>
                  </div>
                ))}
              </CardContent>
            </Card>
          </div>
        </div>
      </div>
    </div>
  );
}