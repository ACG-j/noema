import type {
  AgentCapabilities,
  AgentConfig,
  CapabilitiesSnapshot,
  ChannelConfig,
  ChannelDriverInfo,
  ChannelRuntimeState,
  LogEntry,
  SessionView,
  StatusSnapshot,
} from "./api";

export type Route =
  | { name: "overview" }
  | { name: "channels" }
  | { name: "channel"; id: string }
  | { name: "agents" }
  | { name: "agent"; id: string; sub: "settings" | "persona" | "chat" | "activity" }
  | { name: "logs" };

export interface ChatBubble {
  role: "user" | "assistant" | "error";
  meta: string;
  text: string;
}

export interface AppState {
  route: Route;
  capabilities: CapabilitiesSnapshot;
  status: StatusSnapshot | null;
  channels: ChannelConfig[];
  agents: AgentConfig[];
  sessions: SessionView[];
  logs: LogEntry[];
  wsConnected: boolean;
  connError: string | null;
  authRequired: boolean;
  showTokenModal: boolean;
  notice: { kind: "ok" | "err"; text: string } | null;
  showCreateChannel: boolean;
  showCreateAgent: boolean;
  logLevel: string;
  logQuery: string;
  logPaused: boolean;
  personaLoadedFor: string | null;
  personaPath: string;
  personaContent: string;
  personaLoading: boolean;
  chatByAgent: Record<string, ChatBubble[]>;
  chatBusy: boolean;
  chatChannelByAgent: Record<string, string>;
  chatDraftByAgent: Record<string, string>;
}

export function createInitialState(): AppState {
  return {
    route: parseHash(window.location.hash),
    capabilities: { agent_kinds: [], channel_drivers: [] },
    status: null,
    channels: [],
    agents: [],
    sessions: [],
    logs: [],
    wsConnected: false,
    connError: null,
    authRequired: false,
    showTokenModal: false,
    notice: null,
    showCreateChannel: false,
    showCreateAgent: false,
    logLevel: "all",
    logQuery: "",
    logPaused: false,
    personaLoadedFor: null,
    personaPath: "",
    personaContent: "",
    personaLoading: false,
    chatByAgent: {},
    chatBusy: false,
    chatChannelByAgent: {},
    chatDraftByAgent: {},
  };
}

export function parseHash(hash: string): Route {
  const raw = hash.replace(/^#\/?/, "").split("?")[0];
  const segs = raw.split("/").filter(Boolean).map(decodeURIComponent);
  if (segs[0] === "channels" && segs[1]) return { name: "channel", id: segs[1] };
  if (segs[0] === "channels") return { name: "channels" };
  if (segs[0] === "agents" && segs[1]) {
    const sub = segs[2];
    const valid = sub === "persona" || sub === "chat" || sub === "activity" ? sub : "settings";
    return { name: "agent", id: segs[1], sub: valid };
  }
  if (segs[0] === "agents") return { name: "agents" };
  if (segs[0] === "logs") return { name: "logs" };
  return { name: "overview" };
}

export function navigate(route: Route): void {
  let hash = "#/";
  if (route.name === "channels") hash = "#/channels";
  else if (route.name === "channel") hash = `#/channels/${encodeURIComponent(route.id)}`;
  else if (route.name === "agents") hash = "#/agents";
  else if (route.name === "agent") {
    const suffix = route.sub === "settings" ? "" : `/${route.sub}`;
    hash = `#/agents/${encodeURIComponent(route.id)}${suffix}`;
  } else if (route.name === "logs") hash = "#/logs";
  if (window.location.hash !== hash) window.location.hash = hash;
}

export function agentCap(state: AppState, kind: string): AgentCapabilities | undefined {
  return state.capabilities.agent_kinds.find((k) => k.kind === kind);
}

export function channelDriverInfo(state: AppState, driver: string): ChannelDriverInfo | undefined {
  return state.capabilities.channel_drivers.find((d) => d.driver === driver);
}

export function runtimeStateFor(state: AppState, channelId: string): ChannelRuntimeState | undefined {
  return state.status?.channel_states.find((c) => c.id === channelId);
}

export function boundAgentsForChannel(state: AppState, channelId: string): AgentConfig[] {
  return state.agents.filter((a) => a.bind_channels.includes(channelId));
}

export function sessionsForChannels(state: AppState, channelIds: string[]): SessionView[] {
  const prefixes = channelIds.map((id) => `${id}:`);
  return state.sessions.filter((s) => prefixes.some((p) => s.key.startsWith(p)));
}

export function logsForKeywords(state: AppState, keywords: string[]): LogEntry[] {
  if (keywords.length === 0) return [];
  return state.logs.filter((l) => keywords.some((k) => l.message.includes(k)));
}
