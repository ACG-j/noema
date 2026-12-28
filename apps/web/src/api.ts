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
  mode: string;
  forward_agent_id: string;
  upstream_connected: boolean;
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
  forward_bridges: number;
  enabled_channels: string[];
  enabled_agents: string[];
  channel_states: ChannelRuntimeState[];
}

export interface ChannelConfig {
  id: string;
  protocol: string;
  driver: string;
  subos_name: string;
  endpoint: string;
  access_token: string;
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
  endpoint: string;
  access_token: string;
  self_id: string;
  persona_file: string;
  persona_name: string;
  bind_channels: string[];
  enabled: boolean;
}

export interface BindingView {
  channel_id: string;
  agent_id: string;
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

export interface DispatchRequest {
  channel_id: string;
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

const API_BASE = "/api/v1";

async function extractError(res: Response, path: string): Promise<Error> {
  try {
    const body = (await res.json()) as { error?: string; message?: string };
    const detail = body.message ? `${body.error ?? "error"}: ${body.message}` : (body.error ?? `HTTP ${res.status}`);
    return new Error(detail);
  } catch {
    return new Error(`HTTP ${res.status}: ${API_BASE}${path}`);
  }
}

async function requestJson<T>(path: string, init?: RequestInit): Promise<T> {
  const res = await fetch(`${API_BASE}${path}`, {
    headers: { "Content-Type": "application/json", ...(init?.headers ?? {}) },
    ...init,
  });
  if (!res.ok) {
    throw await extractError(res, path);
  }
  return (await res.json()) as T;
}

async function requestVoid(path: string, init?: RequestInit): Promise<void> {
  const res = await fetch(`${API_BASE}${path}`, {
    headers: { "Content-Type": "application/json", ...(init?.headers ?? {}) },
    ...init,
  });
  if (!res.ok) {
    throw await extractError(res, path);
  }
}

export type NoemaEvent =
  | { type: "hello"; data: StatusSnapshot }
  | { type: "status"; data: StatusSnapshot }
  | { type: "log"; data: LogEntry }
  | { type: "dispatch"; data: DispatchResponse };

export function eventsWsUrl(): string {
  const proto = window.location.protocol === "https:" ? "wss:" : "ws:";
  return `${proto}//${window.location.host}${API_BASE}/events`;
}

export const noemaApi = {
  health: () => requestJson<HealthResponse>("/health"),
  status: () => requestJson<StatusSnapshot>("/status"),
  runtimeChannels: () => requestJson<ChannelRuntimeState[]>("/runtime/channels"),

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

  bindings: () => requestJson<BindingView[]>("/bindings"),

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

  logs: (after = 0, limit = 150, level = "all") => {
    const qs = new URLSearchParams();
    if (after > 0) qs.set("after", String(after));
    qs.set("limit", String(limit));
    if (level && level !== "all") qs.set("level", level);
    return requestJson<LogEntry[]>(`/logs?${qs.toString()}`);
  },
  clearLogs: () => requestVoid("/logs", { method: "DELETE" }),

  dispatch: (payload: DispatchRequest) =>
    requestJson<DispatchResponse>("/messages/dispatch", {
      method: "POST",
      body: JSON.stringify(payload),
    }),
};
