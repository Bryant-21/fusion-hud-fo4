local fusionhud_root = os.scriptdir()

function fusionhud_dirs()
    add_includedirs(path.join(fusionhud_root, "include"), path.join(fusionhud_root, "src"))
end

function fusionhud_use()
    fusionhud_dirs()
    add_files(path.join(fusionhud_root, "src/core/*.cpp"), path.join(fusionhud_root, "src/screens/*.cpp"),
        path.join(fusionhud_root, "src/styles/*/*.cpp"))
    add_packages("zlib")
end

if os.scriptdir() == os.projectdir() then
    includes(os.getenv("COMMONLIBF4_DIR") or "lib/commonlibf4")
    fusionframework_dir = os.getenv("FUSIONFRAMEWORK_DIR") or "extern/fusion-framework-fo4"
    includes(path.join(fusionframework_dir, "xmake.lua"))
    local minhook = fusionframework_minhook_dir()

    set_project("FusionHUD")
    set_version("4.1.1")
    set_languages("c++23")
    set_encodings("utf-8")
    set_warnings("allextra")

    add_rules("mode.debug", "mode.releasedbg")
    add_rules("plugin.vsxmake.autoupdate")
    set_defaultmode("releasedbg")

    add_requires("spdlog v1.16.0", { configs = { header_only = false, wchar = true, std_format = true } })
    add_requires("nlohmann_json v3.12.0")
    add_requires("zlib")
    add_requires("doctest")

    target("FusionHUD")
        add_rules("commonlibf4.plugin", {
            name = "FusionHUD",
            author = "B21",
            description = "Native HUD for Fallout 4 in the fusion-ui styles"
        })
        set_basename("FusionHUD")
        if os.getenv("FO4_BUILD_NO_PROJECT_STAGE") == "1" then
            set_values("commonlib.plugin.install", false)
        end
        set_installdir("$(projectdir)")
        add_files("src/*.cpp", "src/hud/*.cpp", "src/pipboy/*.cpp", "src/inspect/*.cpp", "src/inspect/core/*.cpp",
            "src/sleepwait/*.cpp", "src/looks/*.cpp", "src/special/*.cpp", "src/menus/*.cpp", "src/messagebox/*.cpp", "src/transfer/*.cpp", "src/death/*.cpp",
            "src/loading/*.cpp", "src/lockterm/*.cpp", "src/vats/*.cpp", "src/dialogue/*.cpp", "src/book/*.cpp", "src/perks/*.cpp")
        add_files("src/favorites/*.cpp")
        add_files("src/workshop/*.cpp")
        add_files("src/lists/*.cpp")
        add_files("src/exchange/*.cpp")
        add_files("src/repair/*.cpp")
        add_files("src/legends/*.cpp")
        add_files("src/minigames/*.cpp")
        add_files("src/reputation/*.cpp")
        add_files("src/skyrim/*.cpp")
        add_files("src/oblivion/*.cpp")
        add_files("src/starfield/*.cpp")
        add_files("src/fnvui/*.cpp")
        add_headerfiles("src/**.h")
        add_rules("utils.bin2c", { extensions = { ".toml" } })
        add_files("FusionHUD.toml")
        add_packages("spdlog", "nlohmann_json", "zlib")
        add_defines("COMMONLIB_RUNTIMECOUNT=3")
        fusionframework_use()
        fusionui_use()
        fusionhud_use()
        add_shflags("/PDBALTPATH:FusionHUD.pdb", { force = true })
        add_shflags("/PDBSTRIPPED:$(builddir)/FusionHUD.stripped.pdb", { force = true })
        set_pcxxheader("src/pch.h")

        after_build(function (target)
            if os.getenv("FO4_BUILD_NO_PROJECT_STAGE") == "1" then return end
            local plugin_dir = path.join(os.projectdir(), "F4SE/Plugins")
            os.mkdir(plugin_dir)
            os.cp(target:targetfile(), plugin_dir)
            os.cp(path.join(os.projectdir(), "FusionHUD.toml"), plugin_dir)
            os.cp(path.join(os.projectdir(), "assets/translations/FusionHUD_*.txt"), plugin_dir)
            if os.isfile(target:symbolfile()) then os.cp(target:symbolfile(), plugin_dir) end
            local assets = path.join(plugin_dir, "FusionHUD")
            os.mkdir(assets)
            os.cp(path.join(minhook, "LICENSE.txt"), path.join(assets, "MinHook-LICENSE.txt"))
            os.mkdir(path.join(assets, "icons"))
            os.cp(path.join(os.projectdir(), "assets/icons/fo4.json"), path.join(assets, "icons"))
            os.mkdir(path.join(assets, "Skins"))
            os.cp(path.join(os.projectdir(), "assets/skins/*.json"), path.join(assets, "Skins"))
            os.mkdir(path.join(assets, "ColorSets"))
            os.cp(path.join(os.projectdir(), "assets/ColorSets/Default.toml"), path.join(assets, "ColorSets"))
            os.mkdir(path.join(assets, "QuestGames"))
            os.cp(path.join(os.projectdir(), "assets/QuestGames/*.json"), path.join(assets, "QuestGames"))
        end)

end
