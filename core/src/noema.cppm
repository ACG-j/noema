export module noema;

export import noema.model;
export import noema.process;
export import noema.subos;
export import noema.channel;
export import noema.agent;
export import noema.router;
export import noema.runtime;
export import noema.server;

export namespace noema {

inline constexpr const char* kName = "noema";
inline constexpr const char* kVersion = noema::model::kVersion.data();

}  // namespace noema
