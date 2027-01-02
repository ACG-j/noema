import type {
  AgentConfig,
  BackendContacts,
  BackendQsignStatus,
  BackendStatus,
  CapabilitiesSnapshot,
  ChannelConfig,
  CreateServiceRequest,
  DiagnosticsSnapshot,
  DispatchRequest,
  DispatchResponse,
  HealthResponse,
  LogEntry,
  ManagedServiceState,
  PersonaDocument,
  RuntimeUpgradeResponse,
  ServiceBindingRequest,
  ServiceBindingResponse,
  ServiceLogsResponse,
  SessionView,
  SettingsSnapshot,
  SetupApplyRequest,
  SetupJobStatus,
  SetupProbe,
  StatusSnapshot,
  SubOsListResponse,
  SubOsSession,
  VersionUpdateResult,
  VersionsSnapshot,
} from "./api_types";

export * from "./api_types";

const API_BASE = "/api/v1";
const TOKEN_KEY = "noema.api_token";

export class ApiError extends Error {
  readonly status: number;
  readonly code: string;
  readonly requestId: string;

  constructor(status: number, message: string, code = "", requestId = "") {
    super(message);
    this.status = status;
    this.code = code;
    this.requestId = requestId;
  }
}

export function getApiToken(): string {
  try {
    return window.localStorage.getItem(TOKEN_KEY) ?? "";
  } catch {
    return "";
  }
}

export function setApiToken(token: string): void {
  try {
    const trimmed = token.trim();
    if (trimmed) window.localStorage.setItem(TOKEN_KEY, trimmed);
    else window.localStorage.removeItem(TOKEN_KEY);
  } catch {
    // Ignore storage errors in restricted contexts.
  }
}

function authHeaders(): Record<string, string> {
  const token = getApiToken();
  return token ? { Authorization: `Bearer ${token}` } : {};
}

async function parseError(res: Response, path: string): Promise<ApiError> {
  const headerReqId = res.headers.get("X-Request-Id") ?? "";
  try {
    const body = (await res.json()) as { error?: string; message?: string; request_id?: string };
    const code = body.error ?? "";
    const reqId = body.request_id ?? headerReqId;
    const base = body.message ? `${code || "error"}: ${body.message}` : (code || `HTTP ${res.status}`);
    const detail = reqId ? `${base} [${reqId}]` : base;
    return new ApiError(res.status, detail, code, reqId);
  } catch {
    const detail = headerReqId
      ? `HTTP ${res.status}: ${API_BASE}${path} [${headerReqId}]`
      : `HTTP ${res.status}: ${API_BASE}${path}`;
    return new ApiError(res.status, detail, "", headerReqId);
  }
}

async function requestJson<T>(path: string, init?: RequestInit): Promise<T> {
  const res = await fetch(`${API_BASE}${path}`, {
    ...init,
    headers: { "Content-Type": "application/json", ...authHeaders(), ...(init?.headers ?? {}) },
  });
  if (!res.ok) throw await parseError(res, path);
  return (await res.json()) as T;
}

async function requestVoid(path: string, init?: RequestInit): Promise<void> {
  const res = await fetch(`${API_BASE}${path}`, {
    ...init,
    headers: { "Content-Type": "application/json", ...authHeaders(), ...(init?.headers ?? {}) },
  });
  if (!res.ok) throw await parseError(res, path);
}

export function eventsWsUrl(): string {
  const proto = window.location.protocol === "https:" ? "wss:" : "ws:";
  const token = getApiToken();
  const qs = token ? `?token=${encodeURIComponent(token)}` : "";
  return `${proto}//${window.location.host}${API_BASE}/events${qs}`;
}

export const noemaApi = {
  health: () => requestJson<HealthResponse>("/health"),
  capabilities: () => requestJson<CapabilitiesSnapshot>("/capabilities"),
  settings: () => requestJson<SettingsSnapshot>("/settings"),
  patchSettings: (patch: { default_agent_id?: string; api_token?: string; cors_origins?: string[] }) =>
    requestJson<SettingsSnapshot>("/settings", { method: "PATCH", body: JSON.stringify(patch) }),
  status: () => requestJson<StatusSnapshot>("/status"),
  diagnostics: () => requestJson<DiagnosticsSnapshot>("/diagnostics"),
  channels: () => requestJson<ChannelConfig[]>("/channels"),
  createChannel: (payload: Partial<ChannelConfig>) =>
    requestJson<ChannelConfig>("/channels", { method: "POST", body: JSON.stringify(payload) }),
  patchChannel: (id: string, patch: Partial<ChannelConfig>) =>
    requestJson<ChannelConfig>(`/channels/${encodeURIComponent(id)}`, {
      method: "PATCH",
      body: JSON.stringify(patch),
    }),
  deleteChannel: (id: string) =>
    requestVoid(`/channels/${encodeURIComponent(id)}`, { method: "DELETE" }),
  agents: () => requestJson<AgentConfig[]>("/agents"),
  createAgent: (payload: Partial<AgentConfig>) =>
    requestJson<AgentConfig>("/agents", { method: "POST", body: JSON.stringify(payload) }),
  patchAgent: (id: string, patch: Partial<AgentConfig>) =>
    requestJson<AgentConfig>(`/agents/${encodeURIComponent(id)}`, {
      method: "PATCH",
      body: JSON.stringify(patch),
    }),
  deleteAgent: (id: string) =>
    requestVoid(`/agents/${encodeURIComponent(id)}`, { method: "DELETE" }),
  getPersona: (agentId: string) =>
    requestJson<PersonaDocument>(`/agents/${encodeURIComponent(agentId)}/persona`),
  putPersona: (agentId: string, content: string) =>
    requestJson<PersonaDocument>(`/agents/${encodeURIComponent(agentId)}/persona`, {
      method: "PUT",
      body: JSON.stringify({ agent_id: agentId, path: "", content }),
    }),
  sessions: () => requestJson<SessionView[]>("/sessions"),
  deleteSession: (key: string) =>
    requestVoid(`/sessions/${encodeURIComponent(key)}`, { method: "DELETE" }),
  logs: (after = 0, limit = 200, level = "all", source = "all", q = "") => {
    const qs = new URLSearchParams();
    if (after > 0) qs.set("after", String(after));
    qs.set("limit", String(limit));
    if (level && level !== "all") qs.set("level", level);
    if (source && source !== "all") qs.set("source", source);
    if (q.trim()) qs.set("q", q.trim());
    return requestJson<LogEntry[]>(`/logs?${qs.toString()}`);
  },
  clearLogs: () => requestVoid("/logs", { method: "DELETE" }),
  services: () => requestJson<ManagedServiceState[]>("/services"),
  createService: (payload: CreateServiceRequest) =>
    requestJson<{ ok: boolean; id: string; admin_url: string }>("/services", {
      method: "POST",
      body: JSON.stringify(payload),
    }),
  deleteService: (id: string) =>
    requestVoid(`/services/${encodeURIComponent(id)}`, { method: "DELETE" }),
  setServiceBinding: (id: string, payload: ServiceBindingRequest) =>
    requestJson<ServiceBindingResponse>(`/services/${encodeURIComponent(id)}/binding`, {
      method: "PUT",
      body: JSON.stringify(payload),
    }),
  serviceAction: (id: string, action: "start" | "stop" | "restart") =>
    requestJson<ManagedServiceState>(`/services/${encodeURIComponent(id)}/${action}`, { method: "POST" }),
  serviceAdminUrl: (id: string) =>
    requestJson<{ url: string; dynamic: boolean }>(`/services/${encodeURIComponent(id)}/admin-url`),
  serviceQrBlob: async (id: string): Promise<Blob> => {
    const res = await fetch(`${API_BASE}/services/${encodeURIComponent(id)}/qr?t=${Date.now()}`, {
      headers: authHeaders(),
      cache: "no-store",
    });
    if (!res.ok) throw await parseError(res, `/services/${id}/qr`);
    return res.blob();
  },
  serviceLogs: (id: string, lines = 80) =>
    requestJson<ServiceLogsResponse>(`/services/${encodeURIComponent(id)}/logs?lines=${lines}`),
  backendStatus: (id: string) =>
    requestJson<BackendStatus>(`/services/${encodeURIComponent(id)}/backend/status`),
  backendContacts: (id: string) =>
    requestJson<BackendContacts>(`/services/${encodeURIComponent(id)}/backend/contacts`),
  backendQsign: (id: string) =>
    requestJson<BackendQsignStatus>(`/services/${encodeURIComponent(id)}/backend/qsign`),
  backendLogs: (id: string) =>
    requestJson<unknown>(`/services/${encodeURIComponent(id)}/backend/logs`),
  backendLoginStart: (id: string) =>
    requestJson<unknown>(`/services/${encodeURIComponent(id)}/backend/login/start`, { method: "POST", body: "{}" }),
  backendLogout: (id: string) =>
    requestJson<unknown>(`/services/${encodeURIComponent(id)}/backend/logout`, { method: "POST", body: "{}" }),
  backendQrBlob: async (id: string): Promise<Blob> => {
    const res = await fetch(`${API_BASE}/services/${encodeURIComponent(id)}/backend/qr?t=${Date.now()}`, {
      headers: authHeaders(),
      cache: "no-store",
    });
    if (!res.ok) throw await parseError(res, `/services/${id}/backend/qr`);
    return res.blob();
  },
  setupProbe: () => requestJson<SetupProbe>("/setup/probe"),
  setupStatus: () => requestJson<SetupJobStatus>("/setup/status"),
  setupApply: (payload: SetupApplyRequest) =>
    requestJson<SetupJobStatus>("/setup/apply", { method: "POST", body: JSON.stringify(payload) }),
  setupInstallMiyuIm: () =>
    requestJson<{ ok: boolean; plugin: string }>("/setup/miyu/install-im", { method: "POST", body: "{}" }),
  upgradeServiceRuntime: (id: string, payload: { version?: string; restart?: boolean } = {}) =>
    requestJson<RuntimeUpgradeResponse>(`/services/${encodeURIComponent(id)}/upgrade-runtime`, {
      method: "POST",
      body: JSON.stringify(payload),
    }),
  versions: (refresh = false) =>
    requestJson<VersionsSnapshot>(`/versions${refresh ? "?refresh=1" : ""}`),
  updateVersion: (id: string, payload: { refresh_index?: boolean; upgrade_core?: boolean; upgrade_plugins?: boolean; restart_after_update?: boolean } = {}) =>
    requestJson<VersionUpdateResult>(`/versions/${encodeURIComponent(id)}/update`, {
      method: "POST",
      body: JSON.stringify(payload),
    }),
  subosList: () => requestJson<SubOsListResponse>("/subos"),
  subosPs: () => requestJson<SubOsSession[]>("/subos/ps"),
  subosLogs: (name: string, lines = 80) =>
    requestJson<ServiceLogsResponse>(`/subos/${encodeURIComponent(name)}/logs?lines=${lines}`),
  subosStop: (name: string) =>
    requestVoid(`/subos/${encodeURIComponent(name)}/stop`, { method: "POST" }),
  dispatch: (payload: DispatchRequest) =>
    requestJson<DispatchResponse>("/messages/dispatch", {
      method: "POST",
      body: JSON.stringify(payload),
    }),
};
