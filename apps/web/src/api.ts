export interface HealthResponse {
  ok: boolean;
  service: string;
  version: string;
}

export interface ChannelRuntimeState {
  id: string;
  enabled: boolean;
  active: boolean;
  connected: boolean;
}

export interface RuntimeStats {
  received: number;
  replied: number;
  errors: number;
  skipped: number;
  started_at_ms: number;
}

export interface SettingsSnapshot {
  default_agent_id: string;
  api_token_set: boolean;
  cors_origins: string[];
}

export interface StatusSnapshot {
  service: string;
  version: string;
  listen_host: string;
  listen_port: number;
  channel_count: number;
  agent_count: number;
  active_sessions: number;
  connected_channels: number;
  enabled_channels: string[];
  enabled_agents: string[];
  channel_states: ChannelRuntimeState[];
  stats: RuntimeStats;
}

export interface ChannelConfig {
  id: string;
  protocol: string;
  driver: string;
  subos_name: string;
  endpoint: string;
  access_token: string;
  tls_ca_file: string;
  admin_url: string;
  enabled: boolean;
  require_mention_in_group: boolean;
  allow_groups: string[];
  allow_users: string[];
  trigger_prefixes: string[];
  max_reply_chars: number;
  reply_on_error: boolean;
  error_reply_prefix: string;
}

export interface AgentConfig {
  id: string;
  kind: string;
  command: string;
  args: string[];
  subos_name: string;
  persona_file: string;
  admin_url: string;
  bind_channels: string[];
  enabled: boolean;
}

export interface AgentCapabilities {
  kind: string;
  label: string;
  description: string;
  supports_persona_file: boolean;
  uses_command: boolean;
}

export interface ChannelDriverInfo {
  driver: string;
  label: string;
  description: string;
  default_endpoint: string;
}

export interface CapabilitiesSnapshot {
  agent_kinds: AgentCapabilities[];
  channel_drivers: ChannelDriverInfo[];
}

export interface SessionView {
  key: string;
  session_id: string;
}

export interface PersonaDocument {
  agent_id: string;
  path: string;
  content: string;
}

export interface LogEntry {
  seq: number;
  timestamp_ms: number;
  level: string;
  source: string;
  message: string;
}

export interface ManagedServiceState {
  id: string;
  label: string;
  role: string;
  kind: string;
  deploy_mode: string;
  unit: string;
  subos_name: string;
  admin_url: string;
  backend_kind: string;
  backend_url: string;
  has_backend: boolean;
  bound_mode: string;
  bound_target: string;
  bound_channel_id: string;
  has_config_file: boolean;
  note: string;
  running: boolean;
  can_start: boolean;
  can_stop: boolean;
  can_restart: boolean;
  peer_connected: boolean;
  peer_id: string;
  peer_impl: string;
  peer_version: string;
  status_text: string;
  error: string;
}

export interface CreateServiceRequest {
  id: string;
  label?: string;
  driver?: string;
  mode: "deploy" | "attach";
  webui_port?: number;
  qsign_port?: number;
  onebot_port?: number;
  backend_url?: string;
  backend_env_file?: string;
  backend_config_file?: string;
  endpoint_url?: string;
  unit?: string;
  subos_name?: string;
  bind_mode?: "native" | "channel" | "";
  bind_target?: string;
  bind_port?: number;
  start_now?: boolean;
}

export interface ServiceBindingRequest {
  mode: "native" | "channel" | "none";
  target?: string;
  reverse_ws_port?: number;
  endpoint?: string;
  onebot_port?: number;
  restart?: boolean;
}

export interface ServiceBindingResponse {
  ok: boolean;
  id: string;
  bound_mode: string;
  bound_target: string;
  bound_channel_id: string;
  restart_required: boolean;
  restarted: boolean;
  detail: string;
}

export interface ServiceLogsResponse {
  id: string;
  source: string;
  content: string;
}

export interface SubOsEntry {
  name: string;
  dir: string;
  kind: string;
  view: string;
  commands: number;
  packages: number;
}

export interface SubOsListResponse {
  entries: SubOsEntry[];
}

export interface SubOsSession {
  id: string;
  instance: string;
  backend: string;
  started: string;
  sandbox_pid: number;
  detached: boolean;
}

export interface SetupXlingsProbe {
  available: boolean;
  path: string;
  version: string;
  deepsuki_available: boolean;
  deepsuki_installed: boolean;
  deepsuki_version: string;
  miyu_available: boolean;
  miyu_installed: boolean;
  miyu_version: string;
}

export interface SetupSubosPrereqProbe {
  bwrap_available: boolean;
  bwrap_path: string;
  pasta_available: boolean;
  pasta_path: string;
  ready: boolean;
  missing_hint: string;
}

export interface SetupMiyuProbe {
  host_installed: boolean;
  host_path: string;
  install_source: string;
  version: string;
  im_installed: boolean;
  im_running: boolean;
  im_peer_connected: boolean;
  im_hosts: string[];
  im_ports: number[];
  subos_exists: boolean;
  subos_name: string;
  subos_installed: boolean;
  official_install_cmd: string;
}

export interface SetupBackendProbe {
  id: string;
  service_registered: boolean;
  subos_exists: boolean;
  subos_name: string;
  systemd_unit_exists: boolean;
  running: boolean;
  webui_reachable: boolean;
  has_env_file: boolean;
  backend_url: string;
}

export interface SetupCliAgentProbe {
  id: string;
  label: string;
  command: string;
  args: string[];
  installed: boolean;
  path: string;
}

export interface SetupProbe {
  xlings: SetupXlingsProbe;
  subos_prereq: SetupSubosPrereqProbe;
  miyu: SetupMiyuProbe;
  deepsuki: SetupBackendProbe;
  backends: SetupBackendProbe[];
  cli_agents: SetupCliAgentProbe[];
  active_mode: string;
  active_agent: string;
  ready: boolean;
}

export interface ComponentVersionInfo {
  id: string;
  label: string;
  source: string;
  installed: boolean;
  current_version: string;
  runtime_version: string;
  plugin_version: string;
  latest_version: string;
  index_version: string;
  update_available: boolean;
  can_auto_update: boolean;
  update_hint: string;
  release_url: string;
  release_notes: string;
  error: string;
}

export interface VersionsSnapshot {
  components: ComponentVersionInfo[];
  checked_at_ms: number;
}

export interface RuntimeUpgradeResponse {
  ok: boolean;
  id: string;
  target_version: string;
  binary_path: string;
  backup_path: string;
  restarted_services: string[];
  detail: string;
  error: string;
}

export interface VersionUpdateResult {
  ok: boolean;
  id: string;
  updated?: boolean;
  before_version: string;
  after_version: string;
  restarted: boolean;
  restart_detail: string;
  output: string;
  error: string;
  steps?: SetupStepResult[];
}

export interface SetupApplyRequest {
  default_agent: string;
  miyu_mode: "host" | "subos";
  channel_platform: string;
  channel_backend: string;
  deepsuki_port: number;
  deploy_missing: boolean;
  start_services: boolean;
}

export interface SetupStepResult {
  step: string;
  status: string;
  detail: string;
}

export interface SetupJobStatus {
  running: boolean;
  ok: boolean;
  phase: string;
  error: string;
  next_route: string;
  steps: SetupStepResult[];
}

export interface BackendStatus {
  qq?: string;
  onebot?: string;
  qsign?: string;
  event_stream?: boolean;
  login_sign?: string;
  account?: { user_id?: string | number; uin?: string | number; nickname?: string; name?: string };
  version?: { app_name?: string; app_version?: string; protocol_version?: string };
}

export interface BackendContactItem {
  user_id?: string | number;
  group_id?: string | number;
  nickname?: string;
  remark?: string;
  group_name?: string;
  member_count?: number;
}

export interface BackendContacts {
  friends?: BackendContactItem[];
  groups?: BackendContactItem[];
}

export interface BackendQsignStatus {
  ok?: boolean;
  worker_count?: number;
  runtime_ready?: boolean;
}

export interface DispatchRequest {
  channel_id?: string;
  agent_id?: string;
  chat_id: string;
  chat_type: "private" | "group";
  sender_id: string;
  sender_name: string;
  text: string;
  mentioned_self: boolean;
  deliver: boolean;
}

export interface DispatchResponse {
  ok: boolean;
  skipped: boolean;
  delivered: boolean;
  channel_id: string;
  chat_id: string;
  agent_id: string;
  session_id: string;
  reply_text: string;
  error: string;
}

export type NoemaEvent =
  | { type: "hello"; data: StatusSnapshot }
  | { type: "status"; data: StatusSnapshot }
  | { type: "log"; data: LogEntry }
  | { type: "dispatch"; data: DispatchResponse };

const API_BASE = "/api/v1";
const TOKEN_KEY = "noema.api_token";

export class ApiError extends Error {
  readonly status: number;
  constructor(status: number, message: string) {
    super(message);
    this.status = status;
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
  try {
    const body = (await res.json()) as { error?: string; message?: string };
    const detail = body.message ? `${body.error ?? "error"}: ${body.message}` : (body.error ?? `HTTP ${res.status}`);
    return new ApiError(res.status, detail);
  } catch {
    return new ApiError(res.status, `HTTP ${res.status}: ${API_BASE}${path}`);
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
  logs: (after = 0, limit = 200, level = "all") => {
    const qs = new URLSearchParams();
    if (after > 0) qs.set("after", String(after));
    qs.set("limit", String(limit));
    if (level && level !== "all") qs.set("level", level);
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
