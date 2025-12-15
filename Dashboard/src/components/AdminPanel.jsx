import { useState, useEffect } from "react";
import { motion, AnimatePresence } from "framer-motion";
import { Card } from "./ui/card";
import { Input } from "./ui/input";
import { Label } from "./ui/label";
import { 
  Building2, 
  Users, 
  UserPlus, 
  LogOut, 
  Shield, 
  Trash2,
  RefreshCw,
  ChevronRight,
  ArrowLeft,
  Eye,
  EyeOff,
  Crown,
  User,
  LayoutDashboard
} from "lucide-react";

const API_BASE = import.meta.env.VITE_API_URL || 'http://localhost:3002';

export function AdminPanel({ user, onLogout, onGoToDashboard }) { // ✅ Added onGoToDashboard
  const [activeView, setActiveView] = useState('companies');
  const [companies, setCompanies] = useState([]);
  const [users, setUsers] = useState([]);
  const [selectedCompany, setSelectedCompany] = useState(null);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState("");
  const [success, setSuccess] = useState("");

  const [companyForm, setCompanyForm] = useState({
    name: "",
    code: "",
    contactEmail: "",
    contactPhone: "",
    address: ""
  });

  const [userForm, setUserForm] = useState({
    username: "",
    password: "",
    displayName: "",
    email: "",
    role: "operator",
    companyId: user.companyId
  });

  const [showPassword, setShowPassword] = useState(false);

  const isSuperAdmin = user.role === 'super_admin';
  const isCompanyAdmin = user.role === 'company_admin';

  useEffect(() => {
    if (isSuperAdmin) {
      setActiveView('companies');
      fetchCompanies();
    } else if (isCompanyAdmin) {
    
      setActiveView('users');
      fetchUsers(user.companyId);
    }
  }, []);

  useEffect(() => {
    if (error || success) {
      const timer = setTimeout(() => {
        setError("");
        setSuccess("");
      }, 3000);
      return () => clearTimeout(timer);
    }
  }, [error, success]);

  const getAuthHeaders = () => ({
    'Content-Type': 'application/json',
    'Authorization': `Bearer ${localStorage.getItem('authToken')}`
  });

  const fetchCompanies = async () => {
    setLoading(true);
    try {
      const response = await fetch(`${API_BASE}/api/companies`, {
        headers: getAuthHeaders()
      });
      const data = await response.json();
      if (response.ok) {
        setCompanies(data.companies);
      } else {
        setError(data.error);
      }
    } catch (err) {
      setError('Failed to fetch companies');
    } finally {
      setLoading(false);
    }
  };

  const fetchUsers = async (companyId = null) => {
    setLoading(true);
    try {
      const url = companyId 
        ? `${API_BASE}/api/users?companyId=${companyId}`
        : `${API_BASE}/api/users`;
      
      const response = await fetch(url, {
        headers: getAuthHeaders()
      });
      const data = await response.json();
      if (response.ok) {
        const sortedUsers = data.users.sort((a, b) => {
          if (a.role === 'company_admin' && b.role !== 'company_admin') return -1;
          if (a.role !== 'company_admin' && b.role === 'company_admin') return 1;
          return a.username.localeCompare(b.username);
        });
        setUsers(sortedUsers);
      } else {
        setError(data.error);
      }
    } catch (err) {
      setError('Failed to fetch users');
    } finally {
      setLoading(false);
    }
  };

  const handleCreateCompany = async (e) => {
    e.preventDefault();
    setLoading(true);
    setError("");
    setSuccess("");

    try {
      const response = await fetch(`${API_BASE}/api/companies`, {
        method: 'POST',
        headers: getAuthHeaders(),
        body: JSON.stringify(companyForm)
      });

      const data = await response.json();

      if (response.ok) {
        setSuccess(`Company "${companyForm.name}" created successfully!`);
        setCompanyForm({
          name: "",
          code: "",
          contactEmail: "",
          contactPhone: "",
          address: ""
        });
        await fetchCompanies();
        setTimeout(() => {
          setActiveView('companies');
        }, 1500);
      } else {
        setError(data.error);
      }
    } catch (err) {
      setError('Failed to create company');
    } finally {
      setLoading(false);
    }
  };

  const handleCreateUser = async (e) => {
    e.preventDefault();
    setLoading(true);
    setError("");
    setSuccess("");

    try {
      const response = await fetch(`${API_BASE}/api/users`, {
        method: 'POST',
        headers: getAuthHeaders(),
        body: JSON.stringify(userForm)
      });

      const data = await response.json();

      if (response.ok) {
        setSuccess(`User "${userForm.username}" created successfully!`);
        setUserForm({
          username: "",
          password: "",
          displayName: "",
          email: "",
          role: "operator",
          companyId: selectedCompany?.id || user.companyId
        });
        await fetchUsers(selectedCompany?.id || user.companyId);
        setTimeout(() => {
          setActiveView('users');
        }, 1500);
      } else {
        setError(data.error);
      }
    } catch (err) {
      setError('Failed to create user');
    } finally {
      setLoading(false);
    }
  };

  const handleDeleteUser = async (userId, username) => {
    if (!confirm(`Are you sure you want to delete user "${username}"?`)) return;

    try {
      const response = await fetch(`${API_BASE}/api/users/${userId}`, {
        method: 'DELETE',
        headers: getAuthHeaders()
      });

      if (response.ok) {
        setSuccess('User deleted successfully');
        fetchUsers(selectedCompany?.id || user.companyId);
      } else {
        const data = await response.json();
        setError(data.error);
      }
    } catch (err) {
      setError('Failed to delete user');
    }
  };

  const handleResetMFA = async (userId, username) => {
    if (!confirm(`Reset MFA for "${username}"? They will need to set it up again on next login.`)) return;

    try {
      const response = await fetch(`${API_BASE}/api/users/${userId}/reset-mfa`, {
        method: 'POST',
        headers: getAuthHeaders()
      });

      if (response.ok) {
        setSuccess('MFA reset successfully');
        fetchUsers(selectedCompany?.id || user.companyId);
      } else {
        const data = await response.json();
        setError(data.error);
      }
    } catch (err) {
      setError('Failed to reset MFA');
    }
  };

  const handleSelectCompany = (company) => {
    setSelectedCompany(company);
    fetchUsers(company.id);
    setActiveView('users');
  };

  const handleBackToCompanies = () => {
    setSelectedCompany(null);
    setActiveView('companies');
    fetchCompanies();
  };

  // ============================================
  // RENDER: Companies List (Super Admin Only)
  // ============================================
  const renderCompanies = () => (
    <div className="space-y-4">
      <div className="flex justify-between items-center mb-6">
        <div>
          <h3 className="text-2xl font-semibold text-gray-900">Companies</h3>
          <p className="text-sm text-gray-500 mt-1">Manage all client companies</p>
        </div>
        <button
          onClick={() => setActiveView('create-company')}
          className="flex items-center gap-2 px-4 py-2 bg-gray-900 text-white rounded-lg hover:bg-gray-800 transition-colors"
        >
          <Building2 className="w-4 h-4" />
          Add Company
        </button>
      </div>

      {loading ? (
        <div className="flex justify-center p-12">
          <div className="animate-spin rounded-full h-10 w-10 border-b-2 border-gray-900"></div>
        </div>
      ) : companies.length === 0 ? (
        <div className="text-center py-12 bg-gray-50 rounded-lg border-2 border-dashed border-gray-300">
          <Building2 className="w-16 h-16 text-gray-400 mx-auto mb-4" />
          <p className="text-gray-600 text-lg mb-2">No companies yet</p>
          <p className="text-gray-500 text-sm">Create your first company to get started</p>
        </div>
      ) : (
        <div className="space-y-3">
          {companies.map((company) => (
            <motion.div
              key={company.id}
              initial={{ opacity: 0, y: 10 }}
              animate={{ opacity: 1, y: 0 }}
              whileHover={{ scale: 1.01 }}
              className="p-5 bg-white border-2 border-gray-200 rounded-lg hover:border-gray-900 hover:shadow-md transition-all cursor-pointer group"
              onClick={() => handleSelectCompany(company)}
            >
              <div className="flex justify-between items-center">
                <div className="flex-1">
                  <div className="flex items-center gap-3 mb-2">
                    <h4 className="font-semibold text-xl text-gray-900 group-hover:text-gray-900">
                      {company.name}
                    </h4>
                    <span className={`px-3 py-1 rounded-full text-xs font-semibold ${
                      company.is_active 
                        ? 'bg-green-100 text-green-800' 
                        : 'bg-red-100 text-red-800'
                    }`}>
                      {company.is_active ? 'Active' : 'Inactive'}
                    </span>
                  </div>
                  <div className="flex items-center gap-4 text-sm text-gray-600">
                    <span className="font-mono bg-gray-100 px-2 py-1 rounded">
                      {company.code}
                    </span>
                    {company.contact_email && (
                      <span>{company.contact_email}</span>
                    )}
                  </div>
                </div>
                <div className="flex items-center gap-4">
                  <div className="text-right">
                    <div className="flex items-center gap-2 text-gray-700">
                      <Users className="w-4 h-4" />
                      <span className="font-semibold">{company.user_count}</span>
                      <span className="text-sm text-gray-500">users</span>
                    </div>
                    <div className="text-xs text-gray-500 mt-1">
                      {company.admin_count} admin{company.admin_count !== 1 ? 's' : ''}
                    </div>
                  </div>
                  <ChevronRight className="w-6 h-6 text-gray-400 group-hover:text-gray-900 transition-colors" />
                </div>
              </div>
            </motion.div>
          ))}
        </div>
      )}
    </div>
  );

  // ============================================
  // RENDER: Users List
  // ============================================
  const renderUsers = () => (
    <div className="space-y-4">
      {/* Breadcrumb & Header */}
      {isSuperAdmin && selectedCompany && (
        <div className="flex items-center gap-2 text-sm text-gray-600 mb-4">
          <button 
            onClick={handleBackToCompanies}
            className="hover:text-gray-900 transition-colors"
          >
            Companies
          </button>
          <ChevronRight className="w-4 h-4" />
          <span className="text-gray-900 font-semibold">
            {selectedCompany.name}
          </span>
        </div>
      )}

      <div className="flex justify-between items-center mb-6">
        <div>
          <h3 className="text-2xl font-semibold text-gray-900">
            {isCompanyAdmin ? `${user.companyName} - Users` : 'Users'}
          </h3>
          <p className="text-sm text-gray-500 mt-1">
            {users.length} user{users.length !== 1 ? 's' : ''} in this company
          </p>
        </div>
        <div className="flex gap-2">
          {isSuperAdmin && selectedCompany && (
            <button
              onClick={handleBackToCompanies}
              className="flex items-center gap-2 px-4 py-2 border-2 border-gray-300 rounded-lg hover:border-gray-900 transition-colors"
            >
              <ArrowLeft className="w-4 h-4" />
              Back
            </button>
          )}
          <button
            onClick={() => {
              setUserForm({
                ...userForm,
                companyId: selectedCompany?.id || user.companyId
              });
              setActiveView('create-user');
            }}
            className="flex items-center gap-2 px-4 py-2 bg-gray-900 text-white rounded-lg hover:bg-gray-800 transition-colors"
          >
            <UserPlus className="w-4 h-4" />
            Add User
          </button>
        </div>
      </div>

      {loading ? (
        <div className="flex justify-center p-12">
          <div className="animate-spin rounded-full h-10 w-10 border-b-2 border-gray-900"></div>
        </div>
      ) : users.length === 0 ? (
        <div className="text-center py-12 bg-gray-50 rounded-lg border-2 border-dashed border-gray-300">
          <Users className="w-16 h-16 text-gray-400 mx-auto mb-4" />
          <p className="text-gray-600 text-lg mb-2">No users yet</p>
          <p className="text-gray-500 text-sm">Create your first user to get started</p>
        </div>
      ) : (
        <div className="space-y-3">
          {users.map((u) => (
            <motion.div
              key={u.id}
              initial={{ opacity: 0, y: 10 }}
              animate={{ opacity: 1, y: 0 }}
              className={`p-5 bg-white border-2 rounded-lg ${
                u.role === 'company_admin' 
                  ? 'border-blue-200 bg-blue-50/30' 
                  : 'border-gray-200'
              }`}
            >
              <div className="flex justify-between items-start">
                <div className="flex-1">
                  <div className="flex items-center gap-3 mb-2">
                    {u.role === 'company_admin' ? (
                      <Shield className="w-5 h-5 text-blue-600" />
                    ) : (
                      <User className="w-5 h-5 text-gray-600" />
                    )}
                    <h4 className="font-semibold text-lg">
                      {u.display_name || u.username}
                    </h4>
                  </div>
                  <p className="text-sm text-gray-600 mb-1">@{u.username}</p>
                  {u.email && (
                    <p className="text-sm text-gray-600 mb-3">{u.email}</p>
                  )}
                  <div className="flex gap-2 flex-wrap">
                    <span className={`px-3 py-1 rounded-full text-xs font-semibold ${
                      u.role === 'company_admin' ? 'bg-blue-100 text-blue-800' :
                      'bg-gray-100 text-gray-800'
                    }`}>
                      {u.role === 'company_admin' ? 'Company Admin' : 'Operator'}
                    </span>
                    <span className={`px-3 py-1 rounded-full text-xs font-semibold ${
                      u.mfa_enabled 
                        ? 'bg-green-100 text-green-800' 
                        : 'bg-yellow-100 text-yellow-800'
                    }`}>
                      {u.mfa_enabled ? '🔒 MFA Active' : '⏳ MFA Pending'}
                    </span>
                    {u.last_login && (
                      <span className="px-3 py-1 rounded-full text-xs bg-gray-100 text-gray-600">
                        Last login: {new Date(u.last_login).toLocaleDateString()}
                      </span>
                    )}
                  </div>
                </div>
                {u.id !== user.id && (
                  <div className="flex gap-2">
                    <button
                      onClick={() => handleResetMFA(u.id, u.username)}
                      className="p-2 hover:bg-gray-100 rounded-lg transition-colors"
                      title="Reset MFA"
                    >
                      <RefreshCw className="w-4 h-4 text-gray-600" />
                    </button>
                    <button
                      onClick={() => handleDeleteUser(u.id, u.username)}
                      className="p-2 hover:bg-red-100 rounded-lg transition-colors"
                      title="Delete User"
                    >
                      <Trash2 className="w-4 h-4 text-red-600" />
                    </button>
                  </div>
                )}
              </div>
            </motion.div>
          ))}
        </div>
      )}
    </div>
  );

  // ============================================
  // RENDER: Create Company Form (Super Admin Only)
  // ============================================
  const renderCreateCompany = () => (
    <div>
      <div className="flex items-center gap-2 text-sm text-gray-600 mb-4">
        <button 
          onClick={() => setActiveView('companies')}
          className="hover:text-gray-900 transition-colors"
        >
          Companies
        </button>
        <ChevronRight className="w-4 h-4" />
        <span className="text-gray-900 font-semibold">Create Company</span>
      </div>

      <div className="flex justify-between items-center mb-6">
        <h3 className="text-2xl font-semibold text-gray-900">Create New Company</h3>
        <button
          onClick={() => setActiveView('companies')}
          className="px-4 py-2 border-2 border-gray-300 rounded-lg hover:border-gray-900 transition-colors"
        >
          Cancel
        </button>
      </div>

      <form onSubmit={handleCreateCompany} className="space-y-5">
        <div>
          <Label htmlFor="name" className="text-base font-semibold">Company Name *</Label>
          <Input
            id="name"
            value={companyForm.name}
            onChange={(e) => setCompanyForm({...companyForm, name: e.target.value})}
            placeholder="e.g. ACME Corporation"
            required
            disabled={loading}
            className="mt-2 h-12"
          />
        </div>

        <div>
          <Label htmlFor="code" className="text-base font-semibold">Company Code *</Label>
          <Input
            id="code"
            value={companyForm.code}
            onChange={(e) => setCompanyForm({...companyForm, code: e.target.value.toUpperCase()})}
            placeholder="e.g. ACME"
            required
            disabled={loading}
            className="mt-2 h-12 uppercase"
            maxLength={20}
          />
          <p className="text-xs text-gray-500 mt-1">2-20 alphanumeric characters (used for user login)</p>
        </div>

        <div>
          <Label htmlFor="contactEmail" className="text-base font-semibold">Contact Email</Label>
          <Input
            id="contactEmail"
            type="email"
            value={companyForm.contactEmail}
            onChange={(e) => setCompanyForm({...companyForm, contactEmail: e.target.value})}
            placeholder="contact@company.com"
            disabled={loading}
            className="mt-2 h-12"
          />
        </div>

        <div>
          <Label htmlFor="contactPhone" className="text-base font-semibold">Contact Phone</Label>
          <Input
            id="contactPhone"
            value={companyForm.contactPhone}
            onChange={(e) => setCompanyForm({...companyForm, contactPhone: e.target.value})}
            placeholder="+1 (555) 123-4567"
            disabled={loading}
            className="mt-2 h-12"
          />
        </div>

        <div>
          <Label htmlFor="address" className="text-base font-semibold">Address</Label>
          <Input
            id="address"
            value={companyForm.address}
            onChange={(e) => setCompanyForm({...companyForm, address: e.target.value})}
            placeholder="123 Main St, City, State, ZIP"
            disabled={loading}
            className="mt-2 h-12"
          />
        </div>

        <button
          type="submit"
          disabled={loading}
          className="w-full py-3 bg-gray-900 text-white rounded-lg hover:bg-gray-800 disabled:bg-gray-400 transition-colors font-semibold"
        >
          {loading ? 'Creating...' : 'Create Company'}
        </button>
      </form>
    </div>
  );

  // ============================================
  // RENDER: Create User Form
  // ============================================
  const renderCreateUser = () => (
    <div>
      <div className="flex items-center gap-2 text-sm text-gray-600 mb-4">
        {isSuperAdmin ? (
          <>
            <button 
              onClick={handleBackToCompanies}
              className="hover:text-gray-900 transition-colors"
            >
              Companies
            </button>
            <ChevronRight className="w-4 h-4" />
            <button 
              onClick={() => setActiveView('users')}
              className="hover:text-gray-900 transition-colors"
            >
              {selectedCompany?.name}
            </button>
            <ChevronRight className="w-4 h-4" />
          </>
        ) : (
          <>
            <button 
              onClick={() => setActiveView('users')}
              className="hover:text-gray-900 transition-colors"
            >
              Users
            </button>
            <ChevronRight className="w-4 h-4" />
          </>
        )}
        <span className="text-gray-900 font-semibold">Create User</span>
      </div>

      <div className="flex justify-between items-center mb-6">
        <h3 className="text-2xl font-semibold text-gray-900">Create New User</h3>
        <button
          onClick={() => setActiveView('users')}
          className="px-4 py-2 border-2 border-gray-300 rounded-lg hover:border-gray-900 transition-colors"
        >
          Cancel
        </button>
      </div>

      <form onSubmit={handleCreateUser} className="space-y-5">
       
        {isSuperAdmin && !selectedCompany && (
          <div>
            <Label htmlFor="companyId" className="text-base font-semibold">Company *</Label>
            <select
              id="companyId"
              value={userForm.companyId}
              onChange={(e) => setUserForm({...userForm, companyId: e.target.value})}
              required
              disabled={loading}
              className="w-full mt-2 h-12 px-3 py-2 border-2 border-gray-300 rounded-lg focus:border-gray-900 focus:outline-none"
            >
              <option value="">Select Company</option>
              {companies.map((c) => (
                <option key={c.id} value={c.id}>{c.name}</option>
              ))}
            </select>
          </div>
        )}

        <div>
          <Label htmlFor="username" className="text-base font-semibold">Username *</Label>
          <Input
            id="username"
            value={userForm.username}
            onChange={(e) => setUserForm({...userForm, username: e.target.value})}
            placeholder="john.doe"
            required
            disabled={loading}
            className="mt-2 h-12"
          />
        </div>

        <div>
          <Label htmlFor="password" className="text-base font-semibold">Password *</Label>
          <div className="relative mt-2">
            <Input
              id="password"
              type={showPassword ? "text" : "password"}
              value={userForm.password}
              onChange={(e) => setUserForm({...userForm, password: e.target.value})}
              placeholder="Min 8 characters"
              required
              disabled={loading}
              minLength={8}
              className="h-12 pr-10"
            />
            <button
              type="button"
              onClick={() => setShowPassword(!showPassword)}
              className="absolute right-3 top-1/2 -translate-y-1/2"
            >
              {showPassword ? (
                <EyeOff className="w-5 h-5 text-gray-500" />
              ) : (
                <Eye className="w-5 h-5 text-gray-500" />
              )}
            </button>
          </div>
        </div>

        <div>
          <Label htmlFor="displayName" className="text-base font-semibold">Display Name</Label>
          <Input
            id="displayName"
            value={userForm.displayName}
            onChange={(e) => setUserForm({...userForm, displayName: e.target.value})}
            placeholder="John Doe"
            disabled={loading}
            className="mt-2 h-12"
          />
        </div>

        <div>
          <Label htmlFor="email" className="text-base font-semibold">Email</Label>
          <Input
            id="email"
            type="email"
            value={userForm.email}
            onChange={(e) => setUserForm({...userForm, email: e.target.value})}
            placeholder="john@company.com"
            disabled={loading}
            className="mt-2 h-12"
          />
        </div>

        <div>
          <Label htmlFor="role" className="text-base font-semibold">Role *</Label>
          <select
            id="role"
            value={userForm.role}
            onChange={(e) => setUserForm({...userForm, role: e.target.value})}
            required
            disabled={loading}
            className="w-full mt-2 h-12 px-3 py-2 border-2 border-gray-300 rounded-lg focus:border-gray-900 focus:outline-none"
          >
         
            {isSuperAdmin && <option value="super_admin">Super Admin</option>}
            <option value="company_admin">Company Admin</option>
            <option value="operator">Operator</option>
          </select>
          <p className="text-xs text-gray-500 mt-1">
            {userForm.role === 'company_admin' ? 'Can manage users in this company' : 
             userForm.role === 'operator' ? 'Can operate robots' : 
             'Full system access'}
          </p>
        </div>

        <button
          type="submit"
          disabled={loading}
          className="w-full py-3 bg-gray-900 text-white rounded-lg hover:bg-gray-800 disabled:bg-gray-400 transition-colors font-semibold"
        >
          {loading ? 'Creating...' : 'Create User'}
        </button>

        <p className="text-sm text-gray-600 text-center bg-blue-50 p-3 rounded-lg">
          ℹ️ User will set up MFA on first login
        </p>
      </form>
    </div>
  );

  return (
    <div className="h-screen w-full bg-gray-50 flex items-center justify-center p-8">
      <motion.div
        initial={{ scale: 0.95, opacity: 0 }}
        animate={{ scale: 1, opacity: 1 }}
        className="w-full max-w-4xl"
      >
        <Card className="bg-white shadow-2xl border-2 border-gray-200">
    
          <div className="p-6 border-b-2 border-gray-200 bg-gradient-to-r from-gray-50 to-white">
            <div className="flex justify-between items-center">
              <div className="flex items-center gap-3">
                <div className="p-2 bg-gray-900 rounded-lg">
                  <Crown className="w-6 h-6 text-white" />
                </div>
                <div>
                  <h2 className="text-2xl font-bold text-gray-900">Admin Panel</h2>
                  <p className="text-sm text-gray-600">
                    {user.displayName || user.username} • {isSuperAdmin ? 'Super Administrator' : 'Company Administrator'}
                  </p>
                </div>
              </div>
              <div className="flex gap-2">
              
                <button
                  onClick={onGoToDashboard}
                  className="flex items-center gap-2 px-4 py-2 text-gray-700 hover:bg-gray-100 rounded-lg transition-colors"
                >
                  <LayoutDashboard className="w-4 h-4" />
                  Dashboard
                </button>
                <button
                  onClick={onLogout}
                  className="flex items-center gap-2 px-4 py-2 text-gray-700 hover:bg-gray-100 rounded-lg transition-colors"
                >
                  <LogOut className="w-4 h-4" />
                  Logout
                </button>
              </div>
            </div>
          </div>

          {/* Messages */}
          <AnimatePresence>
            {error && (
              <motion.div
                initial={{ opacity: 0, y: -10 }}
                animate={{ opacity: 1, y: 0 }}
                exit={{ opacity: 0 }}
                className="mx-6 mt-4 p-4 bg-red-50 border-2 border-red-200 rounded-lg text-red-700 font-semibold"
              >
                 {error}
              </motion.div>
            )}
            {success && (
              <motion.div
                initial={{ opacity: 0, y: -10 }}
                animate={{ opacity: 1, y: 0 }}
                exit={{ opacity: 0 }}
                className="mx-6 mt-4 p-4 bg-green-50 border-2 border-green-200 rounded-lg text-green-700 font-semibold"
              >
                 {success}
              </motion.div>
            )}
          </AnimatePresence>

        
          <div className="p-6 max-h-[calc(100vh-220px)] overflow-y-auto">
            <AnimatePresence mode="wait">
              <motion.div
                key={activeView}
                initial={{ opacity: 0, x: 20 }}
                animate={{ opacity: 1, x: 0 }}
                exit={{ opacity: 0, x: -20 }}
                transition={{ duration: 0.2 }}
              >
              
                {activeView === 'companies' && isSuperAdmin && renderCompanies()}
                {activeView === 'users' && renderUsers()}
                {activeView === 'create-company' && isSuperAdmin && renderCreateCompany()}
                {activeView === 'create-user' && renderCreateUser()}
              </motion.div>
            </AnimatePresence>
          </div>
        </Card>
      </motion.div>
    </div>
  );
}