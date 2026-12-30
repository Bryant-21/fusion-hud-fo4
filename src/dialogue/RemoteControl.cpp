#include "pch.h"
#include "dialogue/DialogueMenu.h"
#include "dialogue/Journal.h"
#include "dialogue/core/RemoteChoice.h"

#include <fusionmcp/ProviderAPI.h>
#include <nlohmann/json.hpp>

#include <format>

namespace fusionhud::dialogue {
    namespace {
        using Json = nlohmann::json;
        constexpr std::size_t kLines = 8;

        constexpr std::string_view kStateSchema = R"({"type":"object","properties":{},"additionalProperties":false})";
        constexpr std::string_view kChooseSchema =
            R"({"type":"object","properties":{"number":{"type":"integer","minimum":1,"maximum":128,"description":"Option number from hud.dialogue.state"},)"
            R"("text":{"type":"string","minLength":1,"maxLength":512,"description":"The option's line, or a part only one option has"}},"additionalProperties":false})";

        FUSIONMCP_Status Write(FUSIONMCP_WriteFn writer, void* sink, const Json& envelope) {
            const auto bytes = envelope.dump(-1, ' ', false, Json::error_handler_t::replace);
            return writer(sink, bytes.data(), static_cast<std::uint32_t>(bytes.size())) ? FUSIONMCP_OK : FUSIONMCP_WRITER_FAILED;
        }
        Json Error(const char* code, std::string message) { return {{"ok", false}, {"error", {{"code", code}, {"message", std::move(message)}}}}; }

        Json Conversation() {
            auto recent = journal::RecentLines().entries;
            Json lines = Json::array();
            for (auto it = recent.rbegin(); it != recent.rend() && !it->Divider() && lines.size() < kLines; ++it)
                lines.insert(lines.begin(), Json{{"speaker", it->speaker}, {"player", it->player}, {"text", it->text}});
            return lines;
        }

        Json State() {
            const auto* topics = RE::MenuTopicManager::GetSingleton();
            const bool open = topics && topics->menuOpen;
            const bool awaiting = open && topics->allowInput;
            const auto offer = Offered();
            Json result{{"open", open}, {"speaker", nullptr}, {"awaitingChoice", awaiting}, {"ready", offer.ready}, {"options", Json::array()},
                        {"lines", open ? Conversation() : Json::array()}};
            if (const auto speaker = open ? topics->speaker.get() : nullptr) {
                const char* name = speaker->GetDisplayFullName();
                result["speaker"] = {{"refId", std::format("{:08X}", speaker->GetFormID())}, {"name", name ? name : ""}};
            }
            if (awaiting && !offer.ready) result["notReady"] = offer.blocked.empty() ? "the choices are still being listed" : offer.blocked;
            if (offer.ready) result["layout"] = offer.layout == Layout::List ? "list" : "wheel";
            for (std::size_t i = 0; i < offer.options.size(); ++i) {
                const auto& option = offer.options[i];
                Json entry{{"number", i + 1}, {"text", option.text}, {"said", option.said}};
                if (const auto check = CheckOf(option.difficulty); check != Check::None)
                    entry["speechCheck"] = check == Check::Easy ? "easy" : check == Check::Medium ? "medium" : "hard";
                if (!option.prompt.empty() && option.prompt != option.text) entry["prompt"] = option.prompt;
                result["options"].push_back(std::move(entry));
            }
            return result;
        }

        FUSIONMCP_Status FUSIONMCP_CALL Invoke(void*, const FUSIONMCP_InvocationV1* invocation, FUSIONMCP_WriteFn writer, void* sink) noexcept {
            try {
                const std::string_view command(invocation->command, invocation->command_bytes);
                if (command == "dialogue.state") return Write(writer, sink, {{"ok", true}, {"result", State()}});
                const auto args = Json::parse(std::string_view(invocation->arguments_json, invocation->arguments_bytes));
                const auto offer = Offered();
                if (!offer.ready) return Write(writer, sink, Error("no_choice", offer.blocked.empty() ? "No dialogue choice is offered now" : offer.blocked));
                const auto match = remote::Find(offer.options, args.contains("number") ? std::optional(args["number"].get<int>()) : std::nullopt,
                                                args.value("text", std::string{}));
                if (match.index < 0) return Write(writer, sink, Error("invalid_arguments", match.error));
                if (!Choose(match.index)) return Write(writer, sink, Error("no_choice", "The choice was withdrawn"));
                const auto id = std::format("choice-{}", invocation->request_id);
                return writer(sink, id.data(), static_cast<std::uint32_t>(id.size())) ? FUSIONMCP_PENDING : FUSIONMCP_WRITER_FAILED;
            } catch (...) {
                return FUSIONMCP_INTERNAL_FAILURE;
            }
        }

        FUSIONMCP_Status FUSIONMCP_CALL Poll(void*, const FUSIONMCP_OperationV1*, FUSIONMCP_WriteFn writer, void* sink) noexcept {
            try {
                const auto choice = LastChoice();
                if (choice.state == Chosen::Waiting) return FUSIONMCP_PENDING;
                if (choice.state == Chosen::Dropped) return Write(writer, sink, Error("choice_withdrawn", "The menu closed or stopped taking choices first"));
                return Write(writer, sink, {{"ok", true}, {"result", {{"chosen", choice.text}}}});
            } catch (...) {
                return FUSIONMCP_INTERNAL_FAILURE;
            }
        }

        // A choice is the menu's from the moment it is made; there is nothing to hold back.
        FUSIONMCP_Status FUSIONMCP_CALL Cancel(void*, const FUSIONMCP_OperationV1*) noexcept { return FUSIONMCP_OK; }

        FUSIONMCP_CommandV1 Command(std::string_view name, std::string_view description, std::string_view schema, FUSIONMCP_CommandFlags flags) {
            return {FUSIONMCP_ABI_V1, sizeof(FUSIONMCP_CommandV1), name.data(), static_cast<std::uint32_t>(name.size()), description.data(),
                    static_cast<std::uint32_t>(description.size()), schema.data(), static_cast<std::uint32_t>(schema.size()), FUSIONMCP_OWNER_GAME, flags, 0};
        }
    }

    void InstallRemoteControl() {
        const auto module = GetModuleHandleW(L"FusionMCP.dll");
        const auto getHost = module ? reinterpret_cast<FUSIONMCP_GetHostAPIFn>(GetProcAddress(module, FUSIONMCP_HOST_EXPORT)) : nullptr;
        const auto* host = getHost ? getHost(FUSIONMCP_ABI_V1, sizeof(FUSIONMCP_HostV1)) : nullptr;
        if (!host || host->version != FUSIONMCP_ABI_V1 || host->size != sizeof(FUSIONMCP_HostV1)) return;
        const std::array commands{
            Command("dialogue.state",
                    "Read-only: the conversation the player is in: speaker, the last lines said, whether the game waits for an answer, and the numbered "
                    "answers with their full text (XDI's longer lists too). ready: hud.dialogue.choose takes one now.",
                    kStateSchema, 0),
            Command("dialogue.choose", "Give the answer with this number or text, as a click on it does. Async: completes when the menu took it.", kChooseSchema,
                    FUSIONMCP_COMMAND_MUTATING | FUSIONMCP_COMMAND_ASYNC)};
        constexpr std::string_view kNamespace = "hud";
        const FUSIONMCP_ProviderV1 provider{FUSIONMCP_ABI_V1, sizeof(FUSIONMCP_ProviderV1), kNamespace.data(), static_cast<std::uint32_t>(kNamespace.size()), 0,
                                            nullptr, commands.data(), static_cast<std::uint32_t>(commands.size()), 0, &Invoke, &Poll, &Cancel};
        FUSIONMCP_ProviderHandle handle{};
        if (host->register_provider(&provider, &handle) != FUSIONMCP_OK || host->set_enabled(handle, 1) != FUSIONMCP_OK)
            spdlog::warn("dialogue: Fusion MCP refused the hud.dialogue commands");
        else
            spdlog::info("dialogue: hud.dialogue commands registered with Fusion MCP");
    }
}
