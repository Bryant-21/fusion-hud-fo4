#include "pch.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/Pull.h"
#include "lists/ItemSorter.h"
#include "lists/Parts.h"
#include "pipboy/Parts.h"
#include "pipboy/Scaleform.h"
#include "pipboy/core/QuestCategory.h"
#include "Scaleform/G/GFx_MovieDef.h"

#include <cctype>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::pipboy::tabs {
namespace {
using Value = Scaleform::GFx::Value;
using Movie = Scaleform::GFx::Movie;
namespace menurefs = fusionui::fo4::menurefs;
constexpr const char* kRegistration = "FusionHUDPipboyTabs";
constexpr const char* kCodeObj = "FusionHUD";
constexpr const char* kLoader = "FusionHUD_loader";
constexpr const char* kFactoryPath = "root.FusionHUD.factory";
constexpr const char* kCodePath = "root.FusionHUD";
constexpr const char* kLoaderPath = "root.FusionHUD_loader";
constexpr const char* kMovieURL = "Fusion/PipboyTabs.swf";
constexpr const char* kMovieURLFallback = "Interface/Fusion/PipboyTabs.swf";
constexpr std::string_view kPipboyMovie = "pipboymenu.swf";
bool g_itemCardInputInstalled{};
bool g_tabsOn{};
bool g_questTabsOn{};

enum class AttachResult { Attached, Deferred, Failed };

AttachResult EnsureAttached(Movie& movie, std::string_view url, std::string* reason = nullptr);

bool IsPipboyMenu(std::string_view url)
{
    if (url.size() < kPipboyMovie.size()) return false;
    const auto tail = url.substr(url.size() - kPipboyMovie.size());
    for (std::size_t i = 0; i < tail.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(tail[i])) != kPipboyMovie[i]) return false;
    return true;
}

class ReadyHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (!params.movie || params.argCount < 1 || !params.args[0].IsObject()) return;
        spdlog::info("Pip-Boy tabs: factory ready");
        params.args[0].SetMember("NativeItemCardInput", Value(g_itemCardInputInstalled));
        Value code;
        if (!params.movie->GetVariable(&code, kCodePath) || !code.IsObject() || !code.SetMember("factory", params.args[0]))
            spdlog::error("Pip-Boy tabs: failed to publish the factory on FusionHUD");
    }
};

class LogHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (params.argCount < 1 || !params.args[0].IsString()) return;
        spdlog::info("Pip-Boy tabs: (swf) {}", params.args[0].GetString());
    }
};

// registerInvLayout args are untyped AS3 numbers: a negative, non-finite or huge value would reach
// static_cast<uint32_t> as undefined behavior. core::ValidateLayout applies the tighter bounds
// (id < 32, engine tab < 7, 7..16 rows) afterward.
constexpr double kMaxRegisteredIndex = 64.0;

std::optional<std::uint32_t> BoundedTabIndex(const Value& value)
{
    if (value.IsUInt()) {
        const auto v = value.GetUInt();
        return v <= static_cast<std::uint32_t>(kMaxRegisteredIndex) ? std::optional<std::uint32_t>(v) : std::nullopt;
    }
    if (value.IsInt()) {
        const auto v = value.GetInt();
        return v >= 0 && v <= static_cast<std::int32_t>(kMaxRegisteredIndex) ? std::optional<std::uint32_t>(v) : std::nullopt;
    }
    if (value.IsNumber()) {
        const auto n = value.GetNumber();
        if (!std::isfinite(n) || n < 0.0 || n > kMaxRegisteredIndex) return std::nullopt;
        return static_cast<std::uint32_t>(n);
    }
    return std::nullopt;
}

std::optional<std::uint32_t> ReadFormID(const Value& value)
{
    if (value.IsUInt()) return value.GetUInt();
    if (value.IsInt()) return static_cast<std::uint32_t>(value.GetInt());
    if (!value.IsNumber()) return std::nullopt;
    const auto n = value.GetNumber();
    if (!std::isfinite(n) || n < 0.0 || n > 4294967295.0) return std::nullopt;
    return static_cast<std::uint32_t>(n);
}

std::optional<std::vector<std::uint32_t>> ReadIndexArray(const Value& array, std::uint32_t expectedSize)
{
    if (!array.IsArray() || array.GetArraySize() != expectedSize) return std::nullopt;
    std::vector<std::uint32_t> out;
    out.reserve(expectedSize);
    for (std::uint32_t i = 0; i < expectedSize; ++i) {
        Value element;
        const auto bounded = array.GetElement(i, &element) ? BoundedTabIndex(element) : std::nullopt;
        if (!bounded) return std::nullopt;
        out.push_back(*bounded);
    }
    return out;
}

class RegisterInvLayoutHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (params.retVal) *params.retVal = Value(false);
        if (!params.retVal || params.argCount < 2 || !params.args) return;
        if (!params.args[0].IsArray()) return;
        const auto n = params.args[0].GetArraySize();
        const auto ids = ReadIndexArray(params.args[0], n);
        const auto engineTabs = ReadIndexArray(params.args[1], n);
        if (!ids || !engineTabs || !itemtabs::RegisterLayout(*ids, *engineTabs)) return;
        *params.retVal = Value(true);
        spdlog::info("Pip-Boy tabs: ITEM layout registered ({} rows)", n);
    }
};

class ClearInvLayoutHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params&) override { itemtabs::ClearLayout(); }
};

class InvDisplayTabHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (params.retVal) *params.retVal = Value(static_cast<std::int32_t>(itemtabs::DisplayTab()));
    }
};

class RegisterDataLayoutHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (params.retVal) *params.retVal = Value(false);
        if (!params.retVal || params.argCount < 1 || !params.args || !params.args[0].IsArray()) return;
        const auto n = params.args[0].GetArraySize();
        const auto engineTabs = ReadIndexArray(params.args[0], n);
        if (!engineTabs || !itemtabs::RegisterDataLayout(*engineTabs)) return;
        *params.retVal = Value(true);
        spdlog::info("Pip-Boy tabs: DATA layout registered ({} rows)", n);
    }
};

class ClearDataLayoutHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params&) override { itemtabs::ClearDataLayout(); }
};

class DataDisplayTabHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (params.retVal) *params.retVal = Value(static_cast<std::int32_t>(itemtabs::DataDisplayTab()));
    }
};

class GetNewItemsHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (!params.movie || !params.retVal) return;
        params.movie->CreateArray(params.retVal);
        for (const auto formID : newitems::Recent()) params.retVal->PushBack(Value(formID));
    }
};

class GetQuestCategoryHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (!params.movie || !params.retVal || params.argCount < 1 || !params.args) return;
        const auto id = ReadFormID(params.args[0]);
        const auto* quest = id ? RE::TESForm::GetFormByID<RE::TESQuest>(*id) : nullptr;
        if (!quest) return;
        params.movie->CreateObject(params.retVal);
        const auto claimed = pull::PipboyQuestCategory(quest);
        params.retVal->SetMember("category", Value(core::QuestTab(claimed, quest->data.questType)));
        if (const auto heading = questgames::Of(*quest)) {
            params.retVal->SetMember("game", Value(heading->order));
            params.retVal->SetMember("gameName", Value(heading->name.c_str()));
        }
        // The movie strips the tag itself: a row's text has its <Alias=...> tokens resolved, this name has not.
        const std::string name(RE::TESFullName::GetFullName(*quest));
        params.retVal->SetMember("tagged", Value(itemsorter::Of(nullptr, name).name != name));
        // Miscellaneous-type quests reach DATA only as objectives of one engine row; the child
        // splits them into rows of their own, titled with this name or else their objective.
        if (core::ShowsName(claimed.has_value(), quest->data.questType) && !name.empty())
            params.retVal->SetMember("name", Value(name.c_str()));
    }
};

// Providers' timer rows for the EFFECTS tab (FO4's DataObj has no remaining time).
class GetEffectTimersHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (!params.movie || !params.retVal) return;
        params.movie->CreateArray(params.retVal);
        for (const auto& timer : pull::EffectTimers()) {
            Value row;
            params.movie->CreateObject(&row);
            row.SetMember("name", Value(timer.name.c_str()));
            row.SetMember("remaining", Value(timer.remaining.c_str()));
            params.retVal->PushBack(row);
        }
    }
};

std::string CodeURL(Movie& movie)
{
    Value code, urlVal;
    if (movie.GetVariable(&code, kCodePath) && code.IsObject() && code.GetMember("url", &urlVal) && urlVal.IsString())
        return urlVal.GetString();
    return "(unknown)";
}

class CompleteHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (!params.movie) return;
        const auto* def = params.movie->GetMovieDef();
        const char* pipboyUrl = def ? def->GetFileURL() : nullptr;
        if (!pipboyUrl || !IsPipboyMenu(pipboyUrl)) {
            spdlog::warn("Pip-Boy tabs: complete event from an unexpected movie; ignored");
            return;
        }

        const auto url = CodeURL(*params.movie);
        spdlog::info("Pip-Boy tabs: child movie loaded from {}", url);
        Value loader;
        if (params.movie->GetVariable(&loader, kLoaderPath) && loader.IsObject()) {
            Value content;
            if (loader.GetMember("content", &content) && content.IsObject()) {
                Value diag;
                if (content.GetMember("diag", &diag) && diag.IsString())
                    spdlog::info("Pip-Boy tabs: (swf) diag: {}", diag.GetString());
            }
            Value parent;
            if (!loader.GetMember("parent", &parent) || !parent.IsObject())
                EnsureAttached(*params.movie, pipboyUrl);
        } else {
            spdlog::warn("Pip-Boy tabs: loader handle missing on complete; retry skipped");
        }

        Value factory;
        const bool hasFactory = params.movie->GetVariable(&factory, kFactoryPath) && factory.IsObject();
        spdlog::info("Pip-Boy tabs: factory present after load: {}", hasFactory ? "yes" : "no");
    }
};

class IoErrorHandler : public Scaleform::GFx::FunctionHandler {
public:
    void Call(const Params& params) override
    {
        if (!params.movie) return;
        std::string text;
        if (params.argCount > 0 && params.args[0].IsObject()) {
            Value textVal;
            if (params.args[0].GetMember("text", &textVal) && textVal.IsString()) text = textVal.GetString();
        }
        const auto url = CodeURL(*params.movie);
        spdlog::error("Pip-Boy tabs: child movie failed to load from {}: {}", url, text);

        Value code;
        if (!params.movie->GetVariable(&code, kCodePath) || !code.IsObject()) return;
        Value retriedVal;
        if (code.GetMember("retried", &retriedVal) && retriedVal.IsBoolean() && retriedVal.GetBoolean()) return;

        Value loader;
        if (!params.movie->GetVariable(&loader, kLoaderPath) || !loader.IsObject()) return;

        code.SetMember("retried", Value(true));
        code.SetMember("url", Value(kMovieURLFallback));
        Value request;
        const Value fallbackArg(kMovieURLFallback);
        params.movie->CreateObject(&request, "flash.net.URLRequest", &fallbackArg, 1);
        if (!request.IsObject()) {
            spdlog::error("Pip-Boy tabs: failed to create the retry URLRequest for {}", kMovieURLFallback);
            return;
        }
        if (!loader.Invoke("load", nullptr, &request, 1)) {
            spdlog::error("Pip-Boy tabs: retry loader.load invocation failed for {}", kMovieURLFallback);
            return;
        }
        spdlog::info("Pip-Boy tabs: retrying child movie from {}", kMovieURLFallback);
    }
};

ReadyHandler g_ready;
LogHandler g_log;
RegisterInvLayoutHandler g_registerInvLayout;
ClearInvLayoutHandler g_clearInvLayout;
InvDisplayTabHandler g_invDisplayTab;
RegisterDataLayoutHandler g_registerDataLayout;
ClearDataLayoutHandler g_clearDataLayout;
DataDisplayTabHandler g_dataDisplayTab;
GetNewItemsHandler g_getNewItems;
GetQuestCategoryHandler g_getQuestCategory;
GetEffectTimersHandler g_getEffectTimers;
CompleteHandler g_complete;
IoErrorHandler g_ioError;
bool g_installed = false;

// Idempotent. addChild can fail when the Scaleform callback fires (the movie hasn't advanced yet) without being
// permanent, so that step is retried from CompleteHandler and the PipboyMenu MenuOpenCloseEvent. `reason`, if given,
// is filled in on Failed so callers can tell a deferred addChild from a real failure.
AttachResult EnsureAttached(Movie& movie, std::string_view url, std::string* reason)
{
    auto fail = [&](std::string_view why) -> AttachResult {
        if (reason) *reason = std::string(why);
        return AttachResult::Failed;
    };

    Value root;
    if (!movie.GetVariable(&root, "root") || !root.IsObject()) {
        spdlog::info("Pip-Boy tabs: root not resolvable for {}", url);
        return fail("root not resolvable");
    }

    Value code;
    if (!root.HasMember(kCodeObj)) {
        spdlog::info("Pip-Boy tabs: created code object for {}", url);
        movie.CreateObject(&code);
        Value readyFn, logFn;
        movie.CreateFunction(&readyFn, &g_ready);
        code.SetMember("ready", readyFn);
        movie.CreateFunction(&logFn, &g_log);
        code.SetMember("log", logFn);
        Value registerFn;
        movie.CreateFunction(&registerFn, &g_registerInvLayout);
        code.SetMember("registerInvLayout", registerFn);
        Value clearFn;
        movie.CreateFunction(&clearFn, &g_clearInvLayout);
        code.SetMember("clearInvLayout", clearFn);
        Value displayTabFn;
        movie.CreateFunction(&displayTabFn, &g_invDisplayTab);
        code.SetMember("invDisplayTab", displayTabFn);
        Value registerDataFn, clearDataFn, dataDisplayTabFn;
        movie.CreateFunction(&registerDataFn, &g_registerDataLayout);
        code.SetMember("registerDataLayout", registerDataFn);
        movie.CreateFunction(&clearDataFn, &g_clearDataLayout);
        code.SetMember("clearDataLayout", clearDataFn);
        movie.CreateFunction(&dataDisplayTabFn, &g_dataDisplayTab);
        code.SetMember("dataDisplayTab", dataDisplayTabFn);
        code.SetMember("tabsArmed", Value(g_tabsOn));
        code.SetMember("questTabsArmed", Value(g_questTabsOn));
        code.SetMember("invTabsArmed", Value(itemtabs::Armed()));
        code.SetMember("classifyArmed", Value(itemclass::Armed()));
        code.SetMember("newItemsArmed", Value(newitems::Armed()));
        Value getNewItemsFn;
        movie.CreateFunction(&getNewItemsFn, &g_getNewItems);
        code.SetMember("getNewItems", getNewItemsFn);
        Value questCategoryFn;
        movie.CreateFunction(&questCategoryFn, &g_getQuestCategory);
        code.SetMember("getQuestCategory", questCategoryFn);
        Value effectTimersFn;
        movie.CreateFunction(&effectTimersFn, &g_getEffectTimers);
        code.SetMember("getEffectTimers", effectTimersFn);
        pipboylist::Bind(movie, code);
        providertabs::Bind(movie, code);
        if (!root.SetMember(kCodeObj, code)) {
            spdlog::error("Pip-Boy tabs: {} rejected the FusionHUD code object; tabs disabled", url);
            return fail("code object rejected");
        }
    } else if (!root.GetMember(kCodeObj, &code) || !code.IsObject()) {
        spdlog::error("Pip-Boy tabs: {} FusionHUD code object is missing; tabs disabled", url);
        return fail("code object missing");
    }

    Value loader;
    if (!root.HasMember(kLoader)) {
        spdlog::info("Pip-Boy tabs: created loader for {}", url);
        movie.CreateObject(&loader, "flash.display.Loader");
        if (!loader.IsObject()) {
            spdlog::error("Pip-Boy tabs: {} failed to create the flash.display.Loader; tabs disabled", url);
            return fail("loader creation failed");
        }

        Value request;
        const Value urlArg(kMovieURL);
        movie.CreateObject(&request, "flash.net.URLRequest", &urlArg, 1);
        if (!request.IsObject()) {
            spdlog::error("Pip-Boy tabs: {} failed to create the URLRequest for {}; tabs disabled", url, kMovieURL);
            return fail("URLRequest creation failed");
        }

        Value info;
        if (!loader.GetMember("contentLoaderInfo", &info) || !info.IsObject()) {
            spdlog::error("Pip-Boy tabs: {} loader has no contentLoaderInfo; tabs disabled", url);
            return fail("no contentLoaderInfo");
        }
        Value completeFn, ioErrorFn;
        movie.CreateFunction(&completeFn, &g_complete);
        const Value completeArgs[2] = {Value("complete"), completeFn};
        if (!info.Invoke("addEventListener", nullptr, completeArgs, 2))
            spdlog::error("Pip-Boy tabs: {} failed to register the complete listener", url);
        movie.CreateFunction(&ioErrorFn, &g_ioError);
        const Value ioErrorArgs[2] = {Value("ioError"), ioErrorFn};
        if (!info.Invoke("addEventListener", nullptr, ioErrorArgs, 2))
            spdlog::error("Pip-Boy tabs: {} failed to register the ioError listener", url);

        if (!root.SetMember(kLoader, loader)) {
            spdlog::error("Pip-Boy tabs: {} rejected the loader property; tabs disabled", url);
            return fail("loader property rejected");
        }
        code.SetMember("url", Value(kMovieURL));
        if (!loader.Invoke("load", nullptr, &request, 1)) {
            spdlog::error("Pip-Boy tabs: {} loader.load invocation failed for {}; tabs disabled", url, kMovieURL);
            return fail("loader.load failed");
        }
    } else if (!root.GetMember(kLoader, &loader) || !loader.IsObject()) {
        spdlog::error("Pip-Boy tabs: {} FusionHUD_loader property is missing; tabs disabled", url);
        return fail("loader missing");
    }

    Value parent;
    if (loader.GetMember("parent", &parent) && parent.IsObject()) return AttachResult::Attached;

    if (root.Invoke("addChild", nullptr, &loader, 1)) {
        scaleform::SuppressFocusRect(movie);
        Value childCount;
        std::int64_t n = -1;
        if (root.GetMember("numChildren", &childCount)) {
            if (childCount.IsNumber()) n = static_cast<std::int64_t>(childCount.GetNumber());
            else if (childCount.IsUInt()) n = childCount.GetUInt();
            else if (childCount.IsInt()) n = childCount.GetInt();
        }
        spdlog::info("Pip-Boy tabs: loader attached to {} (root children: {})", url, n);
        return AttachResult::Attached;
    }

    Value attemptsVal;
    std::uint32_t attempts = 0;
    if (code.GetMember("attachAttempts", &attemptsVal)) {
        if (attemptsVal.IsUInt()) attempts = attemptsVal.GetUInt();
        else if (attemptsVal.IsInt()) attempts = static_cast<std::uint32_t>(attemptsVal.GetInt());
        else if (attemptsVal.IsNumber()) attempts = static_cast<std::uint32_t>(attemptsVal.GetNumber());
    }
    ++attempts;
    code.SetMember("attachAttempts", Value(attempts));
    spdlog::info("Pip-Boy tabs: addChild deferred for {} (attempt {})", url, attempts);
    if (reason) *reason = "addChild deferred";
    return AttachResult::Deferred;
}

bool F4SEAPI OnMovieLoaded(Movie* movie, Value* root)
{
    if (!movie || !root || !root->IsObject()) return true;
    const auto* def = movie->GetMovieDef();
    const char* url = def ? def->GetFileURL() : nullptr;
    if (!url || !IsPipboyMenu(url)) return true;
    EnsureAttached(*movie, url);
    return true;
}

class MenuWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    static MenuWatch* GetSingleton()
    {
        static MenuWatch singleton;
        return std::addressof(singleton);
    }

    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event,
                                          RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (event.menuName != RE::PipboyMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
        if (!event.opening) {
            // Synchronous, not a queued AddUITask: a queued task can run after the player has already reopened and
            // re-registered, disarming the fresh registration instead of the dying one. The remembered current tab
            // id survives close; only the layout is disarmed.
            itemtabs::ClearLayout();
            // Before UI::RemoveMoviesQueuedForRemoval drops the engine's code object, while the menu is still mapped.
            if (const auto pipboy = menurefs::Get<RE::PipboyMenu>(); pipboy && pipboy->uiMovie) {
                Value factory;
                if (pipboy->uiMovie->GetVariable(&factory, kFactoryPath) && factory.IsObject() && factory.HasMember("menuClosing"))
                    factory.Invoke("menuClosing");
            }
            return RE::BSEventNotifyControl::kContinue;
        }
        F4SE::GetTaskInterface()->AddUITask([] {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return;
            const auto pipboy = menurefs::Get<RE::PipboyMenu>();
            if (!pipboy) return;
            auto* movie = pipboy->uiMovie.get();
            if (!movie) return;
            std::string reason;
            const auto result = EnsureAttached(*movie, "PipboyMenu (menu open)", &reason);
            if (result == AttachResult::Deferred)
                spdlog::error("Pip-Boy tabs: addChild failed again on menu open; tabs disabled");
            else if (result == AttachResult::Failed)
                spdlog::error("Pip-Boy tabs: menu-open attach skipped ({})", reason);
        });
        return RE::BSEventNotifyControl::kContinue;
    }
};
}

void Install(bool tabsOn, bool questTabsOn)
{
    if (g_installed) return;
    g_tabsOn = tabsOn;
    g_questTabsOn = questTabsOn;
    const auto* scaleform = F4SE::GetScaleformInterface();
    if (!scaleform || !F4SE::GetTaskInterface()) {
        spdlog::error("Pip-Boy tabs: F4SE Scaleform or task interface missing");
        return;
    }
    if (tabsOn) g_itemCardInputInstalled = pipboy::InstallItemCardInput();
    scaleform->Register(kRegistration, OnMovieLoaded);
    spdlog::info("Pip-Boy tabs: PipboyMenu.swf loader registered");
    if (auto* ui = RE::UI::GetSingleton())
        ui->RegisterSink<RE::MenuOpenCloseEvent>(MenuWatch::GetSingleton());
    else
        spdlog::error("Pip-Boy tabs: menu sink not registered; deferred attach unavailable");
    g_installed = true;
}
}
