import type {
  AgentCapabilities,
  AgentConfig,
  BackendContacts,
  BackendQsignStatus,
  BackendStatus,
  CapabilitiesSnapshot,
  ChannelConfig,
  ComponentVersionInfo,
  ChannelDriverInfo,
  ChannelRuntimeState,
  LogEntry,
  ManagedServiceState,
  SessionView,
  SettingsSnapshot,
  SetupJobStatus,
  SetupProbe,
  StatusSnapshot,
  SubOsEntry,
  SubOsSession,
} from "./api";

export type Route =
  | { name: "home" }
  | { name: "setup" }
  | { name: "services" }
  | { name: "service"; id: string }
  | { name: "sessions" }
  | { name: "channel"; id: string }
  | { name: "agents" }
  | { name: "agent"; id: string; sub: "settings" | "persona" | "chat" | "activity" }
  | { name: "logs" }
  | { name: "settings" };

export interface ChatBubble {
  role: "user" | "assistant" | "error";
  meta: string;
  text: string;
}

export interface AppState {
  route: Route;
  capabilities: CapabilitiesSnapshot;
  settings: SettingsSnapshot;
  status: StatusSnapshot | null;
  channels: ChannelConfig[];
  agents: AgentConfig[];
  sessions: SessionView[];
  logs: LogEntry[];
  services: ManagedServiceState[];
  subosEntries: SubOsEntry[];
  subosSessions: SubOsSession[];
  serviceBusyId: string | null;
  serviceLogTitle: string;
  serviceLogSource: string;
  serviceLogContent: string;
  versions: ComponentVersionInfo[];
  versionsLoading: boolean;
  versionBusyId: string | null;
  versionNotesOpenId: string | null;
  setupProbe: SetupProbe | null;
  setupJob: SetupJobStatus | null;
  setupAgentChoice: string;
  setupMiyuMode: "host" | "subos";
  setupDeployMissing: boolean;
  setupStartServices: boolean;
  setupBusy: boolean;
  backendForService: string | null;
  backendLoading: boolean;
  backendError: string;
  backendWarning: string;
  backendStatus: BackendStatus | null;
  backendContacts: BackendContacts | null;
  backendQsign: BackendQsignStatus | null;
  backendLogsText: string;
  backendQrUrl: string;
  backendQrLoading: boolean;
  backendQrPolling: boolean;
  backendContactQuery: string;
  backendContactTab: "friends" | "groups";
  wsConnected: boolean;
  connError: string | null;
  refreshWarnings: string[];
  clientErrors: string[];
  authRequired: boolean;
  tokenError: string;
  showTokenModal: boolean;
  showCreateModal: boolean;
  showCreateAgent: boolean;
  showCreateService: boolean;
  notice: { kind: "ok" | "err"; text: string } | null;
  logMode: "activity" | "raw";
  logLevel: string;
  logSource: string;
  logQuery: string;
  logPaused: boolean;
  personaLoadedFor: string | null;
  personaPath: string;
  personaContent: string;
  personaError: string;
  personaLoading: boolean;
  chatByAgent: Record<string, ChatBubble[]>;
  chatBusy: boolean;
  chatDraftByAgent: Record<string, string>;
}

export function createInitialState(): AppState {
  return {
    route: parseHash(window.location.hash),
    capabilities: { agent_kinds: [], channel_drivers: [] },
    settings: { default_agent_id: "", api_token_set: false, cors_origins: [] },
    status: null,
    channels: [],
    agents: [],
    sessions: [],
    logs: [],
    services: [],
    subosEntries: [],
    subosSessions: [],
    serviceBusyId: null,
    serviceLogTitle: "",
    serviceLogSource: "",
    serviceLogContent: "",
    versions: [],
    versionsLoading: false,
    versionBusyId: null,
    versionNotesOpenId: null,
    setupProbe: null,
    setupJob: null,
    setupAgentChoice: "miyu",
    setupMiyuMode: "host",
    setupDeployMissing: true,
    setupStartServices: true,
    setupBusy: false,
    backendForService: null,
    backendLoading: false,
    backendError: "",
    backendWarning: "",
    backendStatus: null,
    backendContacts: null,
    backendQsign: null,
    backendLogsText: "",
    backendQrUrl: "",
    backendQrLoading: false,
    backendQrPolling: false,
    backendContactQuery: "",
    backendContactTab: "friends",
    wsConnected: false,
    connError: null,
    refreshWarnings: [],
    clientErrors: [],
    authRequired: false,
    tokenError: "",
    showTokenModal: false,
    showCreateModal: false,
    showCreateAgent: false,
    showCreateService: false,
    notice: null,
    logMode: "activity",
    logLevel: "all",
    logSource: "all",
    logQuery: "",
    logPaused: false,
    personaLoadedFor: null,
    personaPath: "",
    personaContent: "",
    personaError: "",
    personaLoading: false,
    chatByAgent: {},
    chatBusy: false,
    chatDraftByAgent: {},
  };
}

export function parseHash(hash: string): Route {
  const raw = hash.replace(/^#\/?/, "").split("?")[0];
  const segs = raw.split("/").filter(Boolean).map(decodeURIComponent);
  if (segs[0] === "setup") return { name: "setup" };
  if (segs[0] === "services" && segs[1]) return { name: "service", id: segs[1] };
  if (segs[0] === "services") return { name: "services" };
  if (segs[0] === "sessions") return { name: "sessions" };
  if (segs[0] === "channels" && segs[1]) return { name: "channel", id: segs[1] };
  if (segs[0] === "agents" && segs[1]) {
    const sub = segs[2];
    const valid = sub === "persona" || sub === "chat" || sub === "activity" ? sub : "settings";
    return { name: "agent", id: segs[1], sub: valid };
  }
  if (segs[0] === "agents") return { name: "agents" };
  if (segs[0] === "logs") return { name: "logs" };
  if (segs[0] === "settings") return { name: "settings" };
  return { name: "home" };
}

export function navigate(route: Route): void {
  let hash = "#/";
  if (route.name === "setup") hash = "#/setup";
  else if (route.name === "services") hash = "#/services";
  else if (route.name === "service") hash = `#/services/${encodeURIComponent(route.id)}`;
  else if (route.name === "sessions") hash = "#/sessions";
  else if (route.name === "channel") hash = `#/channels/${encodeURIComponent(route.id)}`;
  else if (route.name === "agents") hash = "#/agents";
  else if (route.name === "agent") {
    hash = `#/agents/${encodeURIComponent(route.id)}${route.sub === "settings" ? "" : `/${route.sub}`}`;
  } else if (route.name === "logs") hash = "#/logs";
  else if (route.name === "settings") hash = "#/settings";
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

export function bindingLabel(state: AppState, svc: ManagedServiceState): string {
  if (!svc.bound_mode || !svc.bound_target) return "未绑定";
  if (svc.bound_mode === "native") {
    const native = state.services.find((s) => s.id === svc.bound_target);
    return native?.label ?? svc.bound_target;
  }
  return svc.bound_target;
}
