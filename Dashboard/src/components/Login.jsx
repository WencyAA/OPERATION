import { useState, useEffect } from "react";
import { motion } from "framer-motion";
import { Card } from "./ui/card";
import { Input } from "./ui/input";
import { Label } from "./ui/label";
import logoPath from "../assets/logo.png";

// Force the correct URL - bypass any config
const API_BASE = 'http://127.0.0.1:3001';

export function Login({ onLogin }) {
  const [showLoginForm, setShowLoginForm] = useState(false);
  const [canClick, setCanClick] = useState(false);
  const [companyCode, setCompanyCode] = useState("");
  const [username, setUsername] = useState("");
  const [password, setPassword] = useState("");
  const [mfaCode, setMfaCode] = useState("");
  const [step, setStep] = useState('credentials');
  const [tempToken, setTempToken] = useState("");
  const [qrCode, setQrCode] = useState("");
  const [secretKey, setSecretKey] = useState("");
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState("");
  const [isSuperAdmin, setIsSuperAdmin] = useState(false);

  useEffect(() => {
    const timer = setTimeout(() => setCanClick(true), 2000);
    return () => clearTimeout(timer);
  }, []);

  const handleIconClick = () => {
    if (canClick) setShowLoginForm(true);
  };

  // Helper function with timeout
  const fetchWithTimeout = async (url, options = {}, timeout = 10000) => {
    const controller = new AbortController();
    const timeoutId = setTimeout(() => controller.abort(), timeout);

    try {
      const response = await fetch(url, {
        ...options,
        signal: controller.signal
      });
      clearTimeout(timeoutId);
      return response;
    } catch (error) {
      clearTimeout(timeoutId);
      if (error.name === 'AbortError') {
        throw new Error('Request timeout - server not responding');
      }
      throw error;
    }
  };

  const handleCredentialsSubmit = async (e) => {
    e.preventDefault();
    setLoading(true);
    setError("");

    try {
      const response = await fetchWithTimeout(
        `${API_BASE}/api/auth/login`,
        {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ 
            username, 
            password,
            companyCode: isSuperAdmin ? undefined : companyCode.toUpperCase()
          })
        },
        10000 // 10 second timeout
      );

      const data = await response.json();

      if (!response.ok) {
        throw new Error(data.error || 'Login failed');
      }

      setTempToken(data.tempToken);

      if (data.requiresMfaSetup) {
        await handleMfaSetup(data.tempToken);
      } else if (data.requiresMfa) {
        setStep('mfa_verify');
        setLoading(false);
      }

    } catch (err) {
      if (err.message.includes('timeout')) {
        setError('Server not responding. Please check if backend is running on port 3001.');
      } else if (err.message.includes('Failed to fetch')) {
        setError('Cannot connect to server. Please check if backend is running.');
      } else {
        setError(err.message);
      }
      setLoading(false);
    }
  };

  const handleMfaSetup = async (token) => {
    try {
      const response = await fetchWithTimeout(
        `${API_BASE}/api/auth/setup-mfa`,
        {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ tempToken: token })
        },
        10000
      );

      const data = await response.json();

      if (!response.ok) {
        throw new Error(data.error || 'MFA setup failed');
      }

      setQrCode(data.qrCode);
      setSecretKey(data.secret);
      setStep('mfa_setup');
      setLoading(false);

    } catch (err) {
      setError(err.message);
      setLoading(false);
    }
  };

  const handleMfaSubmit = async (e) => {
    e.preventDefault();
    setLoading(true);
    setError("");

    const endpoint = step === 'mfa_setup' 
      ? `${API_BASE}/api/auth/verify-mfa-setup`
      : `${API_BASE}/api/auth/verify-mfa`;

    try {
      const response = await fetchWithTimeout(
        endpoint,
        {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ tempToken, code: mfaCode })
        },
        10000
      );

      const data = await response.json();

      if (!response.ok) {
        throw new Error(data.error || 'MFA verification failed');
      }

      localStorage.setItem('authToken', data.token);
      localStorage.setItem('user', JSON.stringify(data.user));
      
      onLogin(data.user, data.token);

    } catch (err) {
      setError(err.message);
      setMfaCode("");
    } finally {
      setLoading(false);
    }
  };

  const handleBack = () => {
    setStep('credentials');
    setMfaCode("");
    setQrCode("");
    setSecretKey("");
    setTempToken("");
    setError("");
  };

  if (!showLoginForm) {
    return (
      <div className="h-screen w-full bg-gray-50 flex items-center justify-center p-8">
        <div className="flex flex-col items-center gap-8">
          <motion.div
            initial={{ y: 0 }}
            animate={{
              y: [0, -30, 0, -20, 0, -10, 0],
            }}
            transition={{
              duration: 2,
              times: [0, 0.2, 0.4, 0.5, 0.7, 0.85, 1],
              ease: "easeInOut",
            }}
            onClick={handleIconClick}
            className={`${canClick ? "cursor-pointer" : "cursor-default"} transition-transform hover:scale-110`}
            whileHover={canClick ? { scale: 1.1 } : {}}
            whileTap={canClick ? { scale: 0.95 } : {}}
          >
            <div className="bg-white rounded-full p-12 shadow-2xl border-2 border-gray-200">
              <img src={logoPath} alt="Logo" className="w-40 h-40" />
            </div>
          </motion.div>

          <motion.div
            initial={{ opacity: 0 }}
            animate={{ opacity: canClick ? 1 : 0.3 }}
            transition={{ duration: 0.5 }}
            className="text-gray-900 text-center"
          >
            <h1 className="text-4xl mb-2">Intuitive Motion</h1>
            <p className="text-xl text-gray-600">
              {canClick ? "Click to Login" : "Initializing..."}
            </p>
          </motion.div>
        </div>
      </div>
    );
  }

  return (
    <div className="h-screen w-full bg-gray-50 flex items-center justify-center p-8">
      <motion.div
        initial={{ scale: 0.8, opacity: 0 }}
        animate={{ scale: 1, opacity: 1 }}
        transition={{ duration: 0.3 }}
      >
        <Card className="w-full max-w-xl bg-white shadow-2xl border-2 border-gray-200">
          <div className="p-12">
            <div className="flex flex-col items-center mb-10">
              <div className="bg-gray-100 rounded-full p-8 mb-6 border-2 border-gray-200">
                <img src={logoPath} alt="Logo" className="w-24 h-24" />
              </div>
              <h2 className="text-3xl text-gray-900">Intuitive Motion Login</h2>
              <p className="text-gray-600 mt-2 text-lg">Robot Management System</p>
            </div>

            {error && (
              <div className="mb-6 p-4 bg-red-50 border border-red-200 rounded-lg text-red-700">
                <p className="font-semibold mb-1">Error:</p>
                <p>{error}</p>
              </div>
            )}

            {step === 'credentials' && (
              <form onSubmit={handleCredentialsSubmit} className="space-y-6">
                <div className="flex items-center justify-center gap-2 mb-4">
                  <label className="flex items-center gap-2 cursor-pointer text-sm text-gray-600">
                    <input
                      type="checkbox"
                      checked={isSuperAdmin}
                      onChange={(e) => setIsSuperAdmin(e.target.checked)}
                      className="w-4 h-4 rounded border-gray-300"
                    />
                    Login as Super Admin
                  </label>
                </div>

                {!isSuperAdmin && (
                  <div className="space-y-3">
                    <Label htmlFor="companyCode" className="text-lg">Company Code</Label>
                    <Input
                      id="companyCode"
                      type="text"
                      value={companyCode}
                      onChange={(e) => setCompanyCode(e.target.value.toUpperCase())}
                      className="h-14 text-lg px-6 border-2 focus:border-gray-900 rounded-lg uppercase"
                      placeholder="e.g. ACME"
                      required={!isSuperAdmin}
                      disabled={loading}
                    />
                  </div>
                )}

                <div className="space-y-3">
                  <Label htmlFor="username" className="text-lg">Username</Label>
                  <Input
                    id="username"
                    type="text"
                    value={username}
                    onChange={(e) => setUsername(e.target.value)}
                    className="h-14 text-lg px-6 border-2 focus:border-gray-900 rounded-lg"
                    placeholder="Enter your username"
                    required
                    disabled={loading}
                  />
                </div>

                <div className="space-y-3">
                  <Label htmlFor="password" className="text-lg">Password</Label>
                  <Input
                    id="password"
                    type="password"
                    value={password}
                    onChange={(e) => setPassword(e.target.value)}
                    className="h-14 text-lg px-6 border-2 focus:border-gray-900 rounded-lg"
                    placeholder="Enter your password"
                    required
                    disabled={loading}
                  />
                </div>

                <button
                  type="submit"
                  disabled={loading}
                  className="w-full h-14 bg-gray-900 hover:bg-gray-800 disabled:bg-gray-400 text-white rounded-lg transition-colors duration-200 shadow-lg hover:shadow-xl text-lg active:scale-95 transform"
                >
                  {loading ? "Verifying..." : "Continue"}
                </button>
              </form>
            )}

            {step === 'mfa_setup' && (
              <div className="space-y-6">
                <div className="text-center">
                  <h3 className="text-xl font-semibold text-gray-900 mb-2">
                    Set Up Two-Factor Authentication
                  </h3>
                  <p className="text-gray-600">
                    Scan the QR code with your authenticator app
                  </p>
                </div>

                {qrCode ? (
                  <div className="flex justify-center bg-white p-4 rounded-lg">
                    <img src={qrCode} alt="QR Code" className="w-64 h-64" />
                  </div>
                ) : (
                  <div className="flex justify-center p-8">
                    <div className="animate-spin rounded-full h-12 w-12 border-b-2 border-gray-900"></div>
                  </div>
                )}

                {secretKey && (
                  <div className="bg-gray-100 p-4 rounded-lg">
                    <p className="text-sm text-gray-600 mb-2 font-semibold">
                      Manual entry key:
                    </p>
                    <code className="text-sm font-mono break-all select-all bg-white p-2 rounded block">
                      {secretKey}
                    </code>
                  </div>
                )}

                <form onSubmit={handleMfaSubmit} className="space-y-4">
                  <div className="space-y-3">
                    <Label htmlFor="mfaCode" className="text-lg">
                      Enter 6-Digit Code
                    </Label>
                    <Input
                      id="mfaCode"
                      type="text"
                      inputMode="numeric"
                      pattern="[0-9]*"
                      maxLength={6}
                      value={mfaCode}
                      onChange={(e) => setMfaCode(e.target.value.replace(/\D/g, ''))}
                      className="h-14 text-2xl px-6 border-2 focus:border-gray-900 rounded-lg text-center tracking-widest font-mono"
                      placeholder="000000"
                      required
                      autoFocus
                      disabled={loading}
                    />
                  </div>

                  <button
                    type="submit"
                    disabled={loading || mfaCode.length !== 6}
                    className="w-full h-14 bg-gray-900 hover:bg-gray-800 disabled:bg-gray-400 text-white rounded-lg transition-colors duration-200 shadow-lg text-lg"
                  >
                    {loading ? "Verifying..." : "Verify & Complete Setup"}
                  </button>
                </form>

                <button 
                  onClick={handleBack} 
                  className="w-full text-gray-600 hover:text-gray-900 transition-colors text-center py-2"
                >
                  ← Back to login
                </button>
              </div>
            )}

            {step === 'mfa_verify' && (
              <div className="space-y-6">
                <div className="text-center">
                  <h3 className="text-xl font-semibold text-gray-900 mb-2">
                    Two-Factor Authentication
                  </h3>
                  <p className="text-gray-600">
                    Enter the 6-digit code from your authenticator app
                  </p>
                </div>

                <form onSubmit={handleMfaSubmit} className="space-y-4">
                  <div className="space-y-3">
                    <Label htmlFor="mfaCode" className="text-lg">Verification Code</Label>
                    <Input
                      id="mfaCode"
                      type="text"
                      inputMode="numeric"
                      pattern="[0-9]*"
                      maxLength={6}
                      value={mfaCode}
                      onChange={(e) => setMfaCode(e.target.value.replace(/\D/g, ''))}
                      className="h-14 text-2xl px-6 border-2 focus:border-gray-900 rounded-lg text-center tracking-widest font-mono"
                      placeholder="000000"
                      required
                      autoFocus
                      disabled={loading}
                    />
                  </div>

                  <button
                    type="submit"
                    disabled={loading || mfaCode.length !== 6}
                    className="w-full h-14 bg-gray-900 hover:bg-gray-800 disabled:bg-gray-400 text-white rounded-lg transition-colors duration-200 shadow-lg text-lg"
                  >
                    {loading ? "Verifying..." : "Login"}
                  </button>
                </form>

                <button 
                  onClick={handleBack} 
                  className="w-full text-gray-600 hover:text-gray-900 transition-colors text-center py-2"
                >
                  ← Back to login
                </button>
              </div>
            )}
          </div>
        </Card>
      </motion.div>
    </div>
  );
}