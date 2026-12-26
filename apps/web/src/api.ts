export interface HealthResponse {
  ok: boolean;
  service: string;
  version: string;
}

export interface StatusSnapshot {
  service: string;
  version: string;
  listen_host: string;
  listen_port: number;
  channel_count: number;
  agent_count: number;
  active_sessions: number;
  enabled_channels: string[];
  enabled_agents: string[];
}

export interface ChannelConfig {
  id: string;
  protocol: string;
  driver: string;
  subos_name: string;
  endpoint: string;
  access_token: string;
  enabled: boolean;
}

export interface AgentConfig {
  id: string;
  kind: string;
  command: string;
  subos_name: string;
  persona_file: string;
  bind_channels: string[];
  enabled: boolean;
}

export interface BindingView {
  channel_id: string;
  agent_id: string;
}

export interface PersonaDocument {
  agent_id: string;
  path: string;
  content: string;
}

const API_BASE = "/api/v1";

async function requestJson<T>(path: string, init?: RequestInit): Promise<T> {
  const res = await fetch(`${API_BASE}${path}`, {
    headers: { "Content-Type": "application/json", ...(init?.headers ?? {}) },
    ...init,
  });
  if (!res.ok) {
    throw new Error(`HTTP ${res.status}: ${API_BASE}${path}`);
  }
  return (await res.json()) as T;
}

export const noemaApi = {
  health: () => requestJson<HealthResponse>("/health"),
  status: () => requestJson<StatusSnapshot>("/status"),
  channels: () => requestJson<ChannelConfig[]>("/channels"),
  agents: () => requestJson<AgentConfig[]>("/agents"),
  bindings: () => requestJson<BindingView[]>("/bindings"),
  getPersona: (agentId: string) => requestJson<PersonaDocument>(`/agents/${encodeURIComponent(agentId)}/persona`),
  putPersona: (agentId: string, content: string) =>
    requestJson<PersonaDocument>(`/agents/${encodeURIComponent(agentId)}/persona`, {
      method: "PUT",
      body: JSON.stringify({ agent_id: agentId, path: "", content }),
    }),
};
