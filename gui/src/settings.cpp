#include <ps5link.h>
// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <settings.h>
#ifdef PS5LINK_BUILD
#include <QDir>
#include <QEventLoop>
#include <QLockFile>
#include <discoverymanager.h>
#include <ds5btidle.h>
#ifdef _WIN32
#include <ds5bt.h>
#endif
#include <QJsonArray>
#include <QTimer>
#include <QUrlQuery>
#include <psnaccountid.h>
#include <QRegularExpression>
#include <functional>
#include <optional>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>
#endif
#include <SDL.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>
#include <QKeySequence>
#include <QCoreApplication>

#include <chiaki/config.h>

#define SETTINGS_VERSION 2
static const int PORT_GUESS_COUNT_DEFAULT = 75;
static const int PORT_GUESS_SOCKS_DEFAULT = 250;

static const QMap<PlaceboFrameMixer, QString> placebo_frame_mixer_values = {
	{ PlaceboFrameMixer::None, "none" },
	{ PlaceboFrameMixer::Oversample, "oversample" },
	{ PlaceboFrameMixer::Hermite, "hermite" },
	{ PlaceboFrameMixer::Linear, "linear" },
	{ PlaceboFrameMixer::Cubic, "cubic" },
};

static const PlaceboFrameMixer placebo_frame_mixer_default = PlaceboFrameMixer::None;

static const QMap<QString, PlaceboFrameMixer> placebo_frame_mixer_lookup = {
	{ "none", PlaceboFrameMixer::None },
	{ "oversample", PlaceboFrameMixer::Oversample },
	{ "hermite", PlaceboFrameMixer::Hermite },
	{ "linear", PlaceboFrameMixer::Linear },
	{ "cubic", PlaceboFrameMixer::Cubic },
};

static const QMap<PlaceboDeinterlacePreset, QString> placebo_deinterlace_preset_values = {
	{ PlaceboDeinterlacePreset::Default, "default" },
};

static const PlaceboDeinterlacePreset placebo_deinterlace_preset_default = PlaceboDeinterlacePreset::Default;

static const QMap<QString, PlaceboDeinterlacePreset> placebo_deinterlace_preset_lookup = {
	{ "default", PlaceboDeinterlacePreset::Default },
};

static const QMap<PlaceboDeinterlaceAlgorithm, QString> placebo_deinterlace_algo_values = {
	{ PlaceboDeinterlaceAlgorithm::Weave, "weave" },
	{ PlaceboDeinterlaceAlgorithm::Bob, "bob" },
	{ PlaceboDeinterlaceAlgorithm::Yadif, "yadif" },
	{ PlaceboDeinterlaceAlgorithm::Bwdif, "bwdif" },
};

static const PlaceboDeinterlaceAlgorithm placebo_deinterlace_algo_default = PlaceboDeinterlaceAlgorithm::Yadif;

static const QMap<QString, PlaceboDeinterlaceAlgorithm> placebo_deinterlace_algo_lookup = {
	{ "weave", PlaceboDeinterlaceAlgorithm::Weave },
	{ "bob", PlaceboDeinterlaceAlgorithm::Bob },
	{ "yadif", PlaceboDeinterlaceAlgorithm::Yadif },
	{ "bwdif", PlaceboDeinterlaceAlgorithm::Bwdif },
};

static const QString frame_mixer_key = QStringLiteral("settings/placebo_frame_mixer");

static void MigrateSettingsTo2(QSettings *settings)
{
	QList<QMap<QString, QVariant>> hosts;
	int count = settings->beginReadArray("registered_hosts");
	for(int i=0; i<count; i++)
	{
		settings->setArrayIndex(i);
		QMap<QString, QVariant> host;
		for(QString k : settings->allKeys())
			host[k] = settings->value(k);
		hosts.append(host);
	}
	settings->endArray();
	settings->remove("registered_hosts");
	settings->beginWriteArray("registered_hosts");
	int i=0;
	for(const auto &host : hosts)
	{
		settings->setArrayIndex(i);
		settings->setValue("target", (int)CHIAKI_TARGET_PS4_10);
		for(auto it = host.constBegin(); it != host.constEnd(); it++)
		{
			QString k = it.key();
			if(k == "ps4_nickname")
				k = "server_nickname";
			else if(k == "ps4_mac")
				k = "server_mac";
			settings->setValue(k, it.value());
		}
		i++;
	}
	settings->endArray();

	QString hw_decoder = settings->value("settings/hw_decode_engine").toString();
	settings->remove("settings/hw_decode_engine");
	if(hw_decoder != "none")
		settings->setValue("settings/hw_decoder", hw_decoder);
}

static void MigrateSettings(QSettings *settings)
{
	int version_prev = settings->value("version", 0).toInt();
	if(version_prev < 1)
		return;
	if(version_prev > SETTINGS_VERSION)
	{
		CHIAKI_LOGE(NULL, "Settings version %d is higher than application one (%d)", version_prev, SETTINGS_VERSION);
		return;
	}
	while(version_prev < SETTINGS_VERSION)
	{
		version_prev++;
		switch(version_prev)
		{
			case 2:
				CHIAKI_LOGI(NULL, "Migrating settings to 2");
				MigrateSettingsTo2(settings);
				break;
			default:
				break;
		}
	}
}

static void InitializePlaceboSettings(QSettings *settings)
{
	if(settings->contains("placebo_settings/version"))
		return;
	settings->beginGroup("placebo_settings");
	settings->setValue("version", "0");
	settings->setValue("upscaler", "ewa_lanczos");
	settings->setValue("deinterlace", "no");
	settings->setValue("deinterlace_preset", "default");
	settings->setValue("deinterlace_algo", "yadif");
	settings->setValue("deinterlace_skip_spatial", "no");
	settings->setValue("deband", "yes");
	settings->setValue("peak_detect_preset", "high_quality");
	settings->setValue("color_map_preset", "high_quality");
	settings->setValue("contrast_recovery", 0.3);
	settings->setValue("peak_percentile", 99.995);
	settings->endGroup();
}

static void MigrateLegacyFrameMixerSetting(QSettings *settings, QSettings *placebo_settings,
                                           const QStringList *profiles = nullptr, bool allowOverwrite = false)
{
	if (!settings || !placebo_settings)
		return;
	if (settings->contains(frame_mixer_key) && !allowOverwrite)
		return;

	placebo_settings->beginGroup("placebo_settings");
	if (!placebo_settings->contains("frame_mixer")) {
		placebo_settings->endGroup();
		return;
	}
	const QString legacy = placebo_settings->value("frame_mixer").toString().trimmed().toLower();
	if (legacy.isEmpty()) {
		placebo_settings->endGroup();
		return;
	}
	const auto it = placebo_frame_mixer_lookup.constFind(legacy);
	if (it == placebo_frame_mixer_lookup.constEnd()) {
		placebo_settings->endGroup();
		return;
	}
	const QString mapped = placebo_frame_mixer_values[it.value()];

	auto apply_frame_mixer = [&](QSettings &target) {
		if (!allowOverwrite && target.contains(frame_mixer_key))
			return;
		target.setValue(frame_mixer_key, mapped);
	};

	apply_frame_mixer(*settings);
	if (profiles) {
		for (const QString &profile : *profiles) {
			QSettings profile_settings(QSettings::defaultFormat(), QSettings::UserScope, QCoreApplication::organizationName(),
			                           QStringLiteral("%1-%2").arg(QCoreApplication::applicationName(), profile));
			apply_frame_mixer(profile_settings);
		}
	}

	placebo_settings->remove("frame_mixer");
	placebo_settings->endGroup();
}

static void MigrateVideoProfile(QSettings *settings)
{
	if(settings->contains("settings/resolution"))
	{
		settings->setValue("settings/resolution_local_ps5", settings->value("settings/resolution"));
		settings->remove("settings/resolution");
	}
	if(settings->contains("settings/fps"))
	{
		settings->setValue("settings/fps_local_ps5", settings->value("settings/fps"));
		settings->remove("settings/fps");
	}
	if(settings->contains("settings/codec"))
	{
		settings->setValue("settings/codec_local_ps5", settings->value("settings/codec"));
		settings->remove("settings/codec");
	}
	if(settings->contains("settings/bitrate"))
	{
		settings->setValue("settings/bitrate_local_ps5", settings->value("settings/bitrate"));
		settings->remove("settings/bitrate");
	}
}

static void MigrateControllerMappings(QSettings *settings)
{
	QList<QMap<QString, QString>> mappings;
	int count = settings->beginReadArray("controller_mappings");
	for(int i=0; i<count; i++)
	{
		settings->setArrayIndex(i);
		QMap<QString, QString> mapping;
		for(QString k : settings->allKeys())
			mapping.insert(k, settings->value(k).toString());
		mappings.append(mapping);
	}
	settings->endArray();

	settings->beginWriteArray("controller_mappings");
	int i=0;
	for(const auto &mapping : mappings)
	{
		settings->setArrayIndex(i);
		for(auto it = mapping.constBegin(); it != mapping.constEnd(); it++)
		{
			QString k = it.key();
			// change old guid field to new vidpid
			if(k == "guid")
			{
				k = "vidpid";
				settings->remove("guid");
				if(settings->value("vidpid").toString().isEmpty())
					settings->setValue(k, it.value());
			}
			if(k == "vidpid")
			{
				// move decimal vid/pid to hexadecimal vid/pid
				if(it.value().contains(":") && !it.value().contains("x"))
				{
					QStringList ids = it.value().split(u':');
					if(ids.length() == 2)
					{
						auto vid = ids.at(0).toUInt();
						auto pid = ids.at(1).toUInt();
						QString vid_pid = QString("0x%1:0x%2").arg(vid, 4, 16, QChar('0')).arg(pid, 4, 16, QChar('0'));
						settings->setValue(k, vid_pid);
					}
				}
			}
		}
		i++;
	}
	settings->endArray();
}

Settings::Settings(const QString &conf, QObject *parent) : Settings(conf, parent, true)
{
}

Settings::Settings(const QString &conf, QObject *parent, bool initialize) : QObject(parent),
	time_format("yyyy-MM-dd HH:mm:ss t"),
	settings(QSettings::defaultFormat(), QSettings::UserScope, QCoreApplication::organizationName(), conf.isEmpty() ? QCoreApplication::applicationName() : QStringLiteral("%1-%2").arg(QCoreApplication::applicationName(), conf)),
	default_settings(QSettings::defaultFormat(), QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()),
	placebo_settings(QSettings::defaultFormat(), QSettings::UserScope, QCoreApplication::organizationName(), QStringLiteral("pl_render_params"))
{
	settings.setFallbacksEnabled(false);
	manual_hosts_id_next = 0;
	if(!initialize)
		return;

	MigrateSettings(&settings);
	MigrateVideoProfile(&settings);
	MigrateControllerMappings(&settings);
	settings.setValue("version", SETTINGS_VERSION);
	LoadRegisteredHosts();
	LoadHiddenHosts();
	LoadManualHosts();
	LoadControllerMappings();
	default_settings.setFallbacksEnabled(false);
	MigrateSettings(&default_settings);
	MigrateVideoProfile(&default_settings);
	default_settings.setValue("version", SETTINGS_VERSION);
	LoadProfiles();
	InitializePlaceboSettings(&placebo_settings);
	MigrateLegacyFrameMixerSetting(&settings, &placebo_settings, &profiles);
}

#ifdef PS5LINK_BUILD
int Settings::GetGamepadIdleDesktop() const
{
    const int minutes = settings.value("settings/gamepad_idle_desktop", 5).toInt();
    return Ds5BtIdlePolicy::validMinutes(minutes) ? minutes : 5;
}

int Settings::GetGamepadIdleStream() const
{
    const int minutes = settings.value("settings/gamepad_idle_stream", 15).toInt();
    return Ds5BtIdlePolicy::validMinutes(minutes) ? minutes : 15;
}

int Settings::RunLauncherIdleMonitor(const QString &profile, unsigned long parentPid)
{
#ifdef _WIN32
    const HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
    if(!parent)
        return 1;
    const HANDLE monitor = CreateMutexW(nullptr, FALSE, L"Local\\PS5Link.ControllerIdleMonitor");
    const bool singleton = monitor && GetLastError() != ERROR_ALREADY_EXISTS;
    Settings active(profile, nullptr, false);
    if(singleton && active.GetGamepadIdleEnabled() && active.GetGamepadIdleDesktop())
    {
        auto &controller = Ds5BtManager::instance();
        controller.setIdlePolicy({true, active.GetGamepadIdleDesktop(), active.GetGamepadIdleStream(),
            active.GetGamepadIdleKeepCharging()});
        controller.startPassiveIdleMonitor();
        QEventLoop loop;
        QTimer lifetime;
        QObject::connect(&lifetime, &QTimer::timeout, &loop, [&] {
            if(WaitForSingleObject(parent, 0) != WAIT_TIMEOUT)
                loop.quit();
        });
        lifetime.start(500);
        loop.exec();
        controller.shutdown();
    }
    if(monitor)
        CloseHandle(monitor);
    CloseHandle(parent);
    return 0;
#else
    Q_UNUSED(profile)
    Q_UNUSED(parentPid)
    return 1;
#endif
}

int Settings::RunLauncherSettingsCommand(const QString &profile, bool write)
{
    if(!IsValidProfileName(profile))
        return 2;
    Settings active(profile, nullptr, false);
    auto &settings = active.settings;
    static constexpr int heights[] = {0, 1, 1800, 2160};
    static constexpr int lightbars[] = {1, 3, 2, 0};
    static constexpr int polling[] = {1, 2, 4, 8};
    const auto indexOf = [](const auto &values, int value) {
        for(int i = 0; i < int(sizeof(values) / sizeof(values[0])); ++i)
            if(values[i] == value)
                return i;
        return 0;
    };

    const int sr = active.GetDx12DlssSr();
    const int vsr = qBound(0, active.GetRtxVsrQuality(), 4);
    const int timing = active.GetDx12PresentMode();
    const int upscale = active.GetDx12Enabled() && sr ? sr + 5 : vsr ? vsr + 1
        : active.GetDx12Enabled() && active.GetDx12Fsr() ? 1 : 0;
    const QJsonObject values{
        {"Dx12", active.GetDx12Enabled()},
        {"Timing", timing == 2 ? 2 : 1 - timing},
        {"Generator", active.GetLauncherGenerator()},
        {"Upscale", upscale},
        {"Target", indexOf(heights, active.GetDx12UpscaleHeight())},
        {"Buffer", active.GetVideoReorderWindowMs() / 8},
        {"Recover", active.GetIDROnFECFailureEnabled()},
        {"AdaptiveTriggers", active.GetEnableAdaptiveTriggers()},
        {"Haptics", active.GetEnableRumble()},
        {"MutePcAudio", active.GetMutePcAudioWithDualSenseHeadphones()},
        {"MicUnmuted", active.GetStartMicUnmuted()},
        {"Lightbar", indexOf(lightbars, active.GetLightbarMode())},
        {"Polling", indexOf(polling, active.GetControllerPollingMs())},
    };
    struct AdvancedField
    {
        QJsonValue value;
        int min;
        int max;
        std::function<void(QJsonValue)> apply;
        QSet<int> choices;
    };
    QMap<QString, AdvancedField> fields;
    const auto add = [&](const char *key, auto getter, auto setter, int min = 0, int max = 0, QSet<int> choices = {}) {
        const auto value = (active.*getter)();
        using Type = std::decay_t<decltype(value)>;
        QJsonValue json;
        if constexpr(std::is_same_v<Type, bool>)
            json = value;
        else
            json = int(value);
        fields.insert(QLatin1String(key), {json, min, max, [&, setter](QJsonValue input) {
            if constexpr(std::is_same_v<Type, bool>)
                (active.*setter)(input.toBool());
            else
                (active.*setter)(static_cast<Type>(input.toInt()));
        }, std::move(choices)});
    };

    add("LocalResolution", &Settings::GetResolutionLocalPS5, &Settings::SetResolutionLocalPS5, 1, 4);
    add("RemoteResolution", &Settings::GetResolutionRemotePS5, &Settings::SetResolutionRemotePS5, 1, 4);
    add("LocalFps", &Settings::GetFPSLocalPS5, &Settings::SetFPSLocalPS5, 30, 60, {30, 60});
    add("RemoteFps", &Settings::GetFPSRemotePS5, &Settings::SetFPSRemotePS5, 30, 60, {30, 60});
    add("LocalBitrate", &Settings::GetBitrateLocalPS5, &Settings::SetBitrateLocalPS5, 0, 150000);
    add("RemoteBitrate", &Settings::GetBitrateRemotePS5, &Settings::SetBitrateRemotePS5, 0, 150000);
    add("LocalCodec", &Settings::GetCodecLocalPS5, &Settings::SetCodecLocalPS5, 0, 2);
    add("RemoteCodec", &Settings::GetCodecRemotePS5, &Settings::SetCodecRemotePS5, 0, 2);
    add("Discovery", &Settings::GetDiscoveryEnabled, &Settings::SetDiscoveryEnabled);
    add("WifiMode", &Settings::GetWifiStreamingMode, &Settings::SetWifiStreamingMode);
    add("AlwaysIdr", &Settings::GetAlwaysRequestIdr, &Settings::SetAlwaysRequestIdr);
    add("Stats", &Settings::GetShowStreamStats, &Settings::SetShowStreamStats);
    add("KeepDisplayAwake", &Settings::GetPreventDisplaySleep, &Settings::SetPreventDisplaySleep);
    add("DisconnectAction", &Settings::GetDisconnectAction, &Settings::SetDisconnectAction, 0, 2);
    add("SuspendAction", &Settings::GetSuspendAction, &Settings::SetSuspendAction, 0, 1);
    add("Renderer", &Settings::GetRenderBackend, &Settings::SetRenderBackend, 0, 1);
    add("StandardWindow", &Settings::GetWindowType, &Settings::SetWindowType, 0, 5);
    add("WindowWidth", &Settings::GetCustomResolutionWidth, &Settings::SetCustomResolutionWidth, 320, 15360);
    add("WindowHeight", &Settings::GetCustomResolutionHeight, &Settings::SetCustomResolutionHeight, 180, 8640);
    add("ZeroCopy", &Settings::GetUseZeroCopy, &Settings::SetUseZeroCopy);
    add("Dx12Window", &Settings::GetDx12WindowMode, &Settings::SetDx12WindowMode, 0, 2);
    add("PictureAspect", &Settings::GetDx12Aspect, &Settings::SetDx12Aspect, 0, 3);
    add("AmbientStyle", &Settings::GetDx12AmbientStyle, &Settings::SetDx12AmbientStyle, 0, 2);
    add("Sharpness", &Settings::GetDx12Sharpness, &Settings::SetDx12Sharpness, -1, 100);
    add("VideoConcealment", &Settings::GetDx12ErrorConcealment, &Settings::SetDx12ErrorConcealment);
    add("Dither", &Settings::GetDx12Dither, &Settings::SetDx12Dither);
    add("SdrCleanup", &Settings::GetDx12SdrCleanup, &Settings::SetDx12SdrCleanup, 0, 100);
    add("Deband", &Settings::GetDx12Deband, &Settings::SetDx12Deband);
    add("Hdr", &Settings::GetDx12HdrPassthrough, &Settings::SetDx12HdrPassthrough);
    add("HdrPaperWhite", &Settings::GetDx12HdrPaperWhite, &Settings::SetDx12HdrPaperWhite, 120, 400);
    add("Contrast", &Settings::GetDx12Contrast, &Settings::SetDx12Contrast, 80, 130);
    add("Saturation", &Settings::GetDx12Saturation, &Settings::SetDx12Saturation, 50, 150);
    add("Gamma", &Settings::GetDx12Gamma, &Settings::SetDx12Gamma, 80, 125);
    add("GyroReset", &Settings::GetEnableGyroReset, &Settings::SetEnableGyroReset);
    add("GamepadQuit", &Settings::GetGamepadQuitHotkey, &Settings::SetGamepadQuitHotkey);
    add("GamepadIdleEnabled", &Settings::GetGamepadIdleEnabled, &Settings::SetGamepadIdleEnabled);
    add("GamepadIdleDesktop", &Settings::GetGamepadIdleDesktop, &Settings::SetGamepadIdleDesktop, 0, 60, {0, 1, 5, 10, 15, 30, 60});
    add("GamepadIdleStream", &Settings::GetGamepadIdleStream, &Settings::SetGamepadIdleStream, 0, 60, {0, 1, 5, 10, 15, 30, 60});
    add("GamepadIdleKeepCharging", &Settings::GetGamepadIdleKeepCharging, &Settings::SetGamepadIdleKeepCharging);
    add("Keyboard", &Settings::GetKeyboardEnabled, &Settings::SetKeyboardEnabled);
    add("MouseTouch", &Settings::GetMouseTouchEnabled, &Settings::SetMouseTouchEnabled);
    add("RumbleIntensity", &Settings::GetRumbleHapticsIntensity, &Settings::SetRumbleHapticsIntensity, 0, 5);
    add("SystemVolume", &Settings::GetVolumeControlsSystem, &Settings::SetVolumeControlsSystem);

    QJsonArray consoles;
    const int consoleCount = settings.beginReadArray("registered_hosts");
    for(int index = 0; index < consoleCount; ++index)
    {
        settings.setArrayIndex(index);
        const auto mac = settings.value("server_mac").toByteArray();
        if(mac.size() != 6)
            continue;
        const auto target = static_cast<ChiakiTarget>(settings.value("target").toUInt());
        consoles.append(QJsonObject{{"Id", QString::fromLatin1(mac.toHex())},
            {"Name", settings.value("server_nickname").toString()}, {"Ps5", chiaki_target_is_ps5(target)}});
    }
    settings.endArray();
    const auto preferredMac = settings.value("settings/auto_connect_mac").toByteArray();
    const auto preferredConsole = QString::fromLatin1(preferredMac.toHex());
    if(!write)
    {
        QJsonArray missing;
        const auto markMissing = [&](const char *field, const char *key) {
            if(!settings.contains(QLatin1String(key)))
                missing.append(QLatin1String(field));
        };
        markMissing("Dx12", "settings/dx12_enabled");
        markMissing("Timing", "settings/dx12_present_mode");
        if(!settings.contains("settings/dx12_interpolation"))
            markMissing("Generator", "settings/dx12_frame_generation");
        if(!settings.contains("settings/dx12_fsr") && !settings.contains("settings/dx12_dlss_sr"))
            markMissing("Upscale", "settings/rtx_vsr_quality");
        markMissing("Target", "settings/dx12_upscale_height");
        markMissing("Buffer", "settings/video_reorder_window_ms");
        markMissing("Recover", "settings/idr_on_fec_failure");
        markMissing("AdaptiveTriggers", "settings/enable_adaptive_triggers");
        markMissing("Haptics", "settings/enable_rumble");
        markMissing("MicUnmuted", "settings/start_mic_unmuted");
        markMissing("Lightbar", "settings/lightbar_mode");
        markMissing("Polling", "settings/controller_polling_ms");
        QJsonObject advanced;
        for(auto it = fields.constBegin(); it != fields.constEnd(); ++it)
            advanced.insert(it.key(), it->value);
        active.default_settings.setFallbacksEnabled(false);
        active.LoadProfiles();
        QJsonArray profiles{QString()};
        for(const auto &name : active.GetProfiles())
            if(!name.isEmpty())
                profiles.append(name);
        const auto json = QJsonDocument(QJsonObject{{"Profile", profile}, {"Values", values}, {"Missing", missing},
            {"Advanced", advanced}, {"Consoles", consoles}, {"PreferredConsole", preferredConsole}, {"Profiles", profiles},
            {"PsnLinked", !active.GetPsnRefreshToken().isEmpty() && !active.GetPsnAccountId().isEmpty()}}).toJson(QJsonDocument::Compact);
        return std::fwrite(json.constData(), 1, json.size(), stdout) == size_t(json.size()) && std::fflush(stdout) == 0 ? 0 : 1;
    }

    char input[4096];
    const auto bytes = std::fread(input, 1, sizeof(input), stdin);
    if(bytes == sizeof(input) || std::ferror(stdin))
        return 2;
    const auto document = QJsonDocument::fromJson(QByteArray(input, bytes));
    if(!document.isObject())
        return 2;
    const auto request = document.object();
    const auto expectedProfile = request.value("Profile");
    if(!expectedProfile.isString() || expectedProfile.toString() != profile)
        return 3;
    if(!request.value("Values").isObject())
        return 2;
    const auto patch = request.value("Values").toObject();
    const QJsonObject limits{{"Timing", 2}, {"Generator", 8}, {"Upscale", 7}, {"Target", 3},
        {"Buffer", 2}, {"Lightbar", 3}, {"Polling", 3}};
    for(auto it = patch.constBegin(); it != patch.constEnd(); ++it)
    {
        const auto current = values.value(it.key());
        if(current.isBool() && it.value().isBool())
            continue;
        const int value = it.value().toInt(-1);
        if(!current.isDouble() || value < 0 || value > limits.value(it.key()).toInt(-1))
            return 2;
    }

    if(request.contains("Advanced") && !request.value("Advanced").isObject())
        return 2;
    const auto advanced = request.value("Advanced").toObject();
    for(auto it = advanced.constBegin(); it != advanced.constEnd(); ++it)
    {
        const auto field = fields.constFind(it.key());
        if(field == fields.constEnd())
            return 2;
        if(field->value.isBool())
        {
            if(!it.value().isBool())
                return 2;
        }
        else
        {
            const auto value = it.value().toInt(field->min - 1);
            if(value < field->min || value > field->max || (!field->choices.isEmpty() && !field->choices.contains(value)))
                return 2;
        }
    }
    if(request.contains("PreferredConsole"))
    {
        if(!request.value("PreferredConsole").isString())
            return 2;
        const auto target = request.value("PreferredConsole").toString();
        bool valid = target.isEmpty();
        for(const auto &console : consoles)
            valid |= console.toObject().value("Id").toString() == target;
        if(!valid)
            return 2;
        active.SetAutoConnectHost(QByteArray::fromHex(target.toLatin1()));
    }
    for(auto it = advanced.constBegin(); it != advanced.constEnd(); ++it)
        fields.constFind(it.key())->apply(it.value());

    const auto apply = [&](const char *key, auto setter) {
        if(patch.contains(QLatin1String(key)))
            setter(patch.value(QLatin1String(key)));
    };
    apply("Dx12", [&](auto v) { active.SetDx12Enabled(v.toBool()); });
    apply("Timing", [&](auto v) { const int value = v.toInt(); active.SetDx12PresentMode(value == 2 ? 2 : 1 - value); });
    apply("Generator", [&](auto v) { active.SetDx12FrameGeneration(v.toInt()); });
    apply("Upscale", [&](auto v) {
        const int scaler = v.toInt();
        active.SetDx12Fsr(scaler == 1);
        active.SetRtxVsrQuality(scaler >= 2 && scaler <= 5 ? scaler - 1 : 0);
        active.SetDx12DlssSr(scaler >= 6 ? scaler - 5 : 0);
    });
    apply("Target", [&](auto v) { active.SetDx12UpscaleHeight(heights[v.toInt()]); });
    apply("Buffer", [&](auto v) { active.SetVideoReorderWindowMs(v.toInt() * 8); });
    apply("Recover", [&](auto v) { active.SetIDROnFECFailureEnabled(v.toBool()); });
    apply("AdaptiveTriggers", [&](auto v) { active.SetEnableAdaptiveTriggers(v.toBool()); });
    apply("Haptics", [&](auto v) { active.SetEnableRumble(v.toBool()); });
    apply("MutePcAudio", [&](auto v) { active.SetMutePcAudioWithDualSenseHeadphones(v.toBool()); });
    apply("MicUnmuted", [&](auto v) { active.SetStartMicUnmuted(v.toBool()); });
    apply("Lightbar", [&](auto v) { active.SetLightbarMode(lightbars[v.toInt()]); });
    apply("Polling", [&](auto v) { active.SetControllerPollingMs(polling[v.toInt()]); });
    settings.sync();
    return settings.status() == QSettings::NoError ? 0 : 1;
}
int Settings::RunLauncherProfileCommand(const QString &profile, const QString &operation, const QString &value)
{
    if(!IsValidProfileName(profile))
        return 2;
    Settings active(profile, nullptr, false);
    active.default_settings.setFallbacksEnabled(false);
    if(operation != "export" && !QDir().mkpath(QFileInfo(active.default_settings.fileName()).absolutePath()))
        return 1;
    QLockFile profileLock(active.default_settings.fileName() + ".launcher-profile.lock");
    if(operation != "export" && !profileLock.tryLock(1000))
        return 1;
    active.default_settings.sync();
    active.LoadProfiles();
    if(operation == "switch")
    {
        if(!value.isEmpty() && !active.profiles.contains(value))
            return 2;
        // Switching from the launcher should have the same effect as selecting a profile in the client.
        active.SetCurrentProfile(value);
        active.default_settings.sync();
        return active.default_settings.status() == QSettings::NoError ? 0 : 1;
    }

    const QFileInfo file(value);
    if(!file.isAbsolute() || file.suffix().compare("ini", Qt::CaseInsensitive) != 0)
        return 2;
    if(operation == "export")
    {
        // An export must never overwrite application-owned settings.
        const QFileInfo profileFile(active.settings.fileName());
        if(QDir::cleanPath(file.absolutePath()).compare(QDir::cleanPath(profileFile.absolutePath()), Qt::CaseInsensitive) == 0
            || (!file.canonicalFilePath().isEmpty()
                && QFileInfo(file.canonicalFilePath()).absolutePath().compare(profileFile.canonicalPath(), Qt::CaseInsensitive) == 0))
            return 2;
        active.LoadRegisteredHosts();
        active.LoadHiddenHosts();
        active.LoadManualHosts();
        active.LoadControllerMappings();
        return active.ExportSettings(value) ? 0 : 1;
    }
    if(operation != "import" || !file.isFile() || !file.isReadable())
        return 2;

    QString name = file.completeBaseName().left(60);
    name.replace(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N} _.-]")), QStringLiteral("_"));
    name = name.trimmed();
    if(name.isEmpty())
        name = QStringLiteral("Imported profile");
    const auto exists = [&](const QString &candidate) {
        Settings existing(candidate, nullptr, false);
        return QStringList(active.profiles).contains(candidate, Qt::CaseInsensitive)
            || QFileInfo::exists(existing.settings.fileName());
    };
    const QString base = name;
    for(int suffix = 2; exists(name); ++suffix)
        name = QStringLiteral("%1 (%2)").arg(base).arg(suffix);
    return active.ImportSettings(value, name) ? 0 : 4;
}

int Settings::RunLauncherSetupCommand(const QString &profile, const QString &operation)
{
    if(!IsValidProfileName(profile))
        return 2;
    if(chiaki_lib_init() != CHIAKI_ERR_SUCCESS)
        return 1;

    if(operation == "psn-url")
    {
        char duid[CHIAKI_DUID_STR_SIZE];
        size_t length = sizeof(duid);
        chiaki_holepunch_generate_client_device_uid(duid, &length);
        const QUrl url(PSNAuth::LOGIN_URL + "duid=" + QString::fromLatin1(duid) + "&");
        const auto response = QJsonDocument(QJsonObject{{"Url", QString::fromLatin1(url.toEncoded())}}).toJson(QJsonDocument::Compact);
        return std::fwrite(response.constData(), 1, response.size(), stdout) == size_t(response.size())
            && std::fflush(stdout) == 0 ? 0 : 1;
    }

    if(operation == "discover")
    {
        qRegisterMetaType<QList<DiscoveryHost>>();
        Settings active(profile, nullptr, false);
        active.LoadRegisteredHosts();
        active.LoadManualHosts();
        DiscoveryManager discovery(nullptr, false);
        discovery.SetSettings(&active);
        QEventLoop loop;
        discovery.SetActive(true);
        if(!discovery.GetActive())
            return 1;
        QTimer::singleShot(2600, &loop, &QEventLoop::quit);
        loop.exec();
        QJsonArray devices;
        for(const auto &host : discovery.GetHosts())
            if(!host.host_addr.isEmpty())
                devices.append(QJsonObject{{"Name", host.host_name}, {"Address", host.host_addr}, {"Ps5", host.ps5},
                    {"Id", QString::fromLatin1(QByteArray::fromHex(host.host_id.toLatin1()).toHex())},
                    {"State", QString::fromLatin1(chiaki_discovery_host_state_string(host.state))},
                    {"RunningApp", host.running_app_name.trimmed()}});
        const auto response = QJsonDocument(devices).toJson(QJsonDocument::Compact);
        return std::fwrite(response.constData(), 1, response.size(), stdout) == size_t(response.size())
            && std::fflush(stdout) == 0 ? 0 : 1;
    }

    char input[8192];
    const size_t count = std::fread(input, 1, sizeof(input), stdin);
    if(count == sizeof(input) || std::ferror(stdin))
        return 2;
    const auto request = QJsonDocument::fromJson(QByteArray(input, count)).object();
    if(!request.value("Profile").isString() || request.value("Profile").toString() != profile)
        return 3;
    Settings active(profile, nullptr, false);
    active.default_settings.setFallbacksEnabled(false);
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);

    if(operation == "psn-login")
    {
        const QUrl expected(QString::fromStdString(PSNAuth::REDIRECT_PAGE));
        const QUrl redirect(request.value("Redirect").toString(), QUrl::StrictMode);
        const auto codes = QUrlQuery(redirect).allQueryItemValues("code", QUrl::FullyDecoded);
        if(!redirect.isValid() || redirect.scheme() != expected.scheme() || redirect.host() != expected.host()
            || redirect.port(443) != expected.port(443) || redirect.path() != expected.path()
            || !redirect.userInfo().isEmpty() || codes.size() != 1 || codes.first().isEmpty())
            return 2;

        PSNAccountID psn(&active, nullptr, false);
        bool success = false;
        QObject::connect(&psn, &PSNAccountID::AccountIDResponse, &loop, [&] { success = true; });
        QObject::connect(&psn, &PSNAccountID::Finished, &loop, &QEventLoop::quit);
        QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
        deadline.start(25000);
        psn.GetPsnAccountId(codes.first());
        loop.exec();
        if(!success)
            return 5;

        const auto &credentials = psn.GetCredentials();
        const auto access = Ps5LinkEncodeSecret(credentials.accessToken);
        const auto refresh = Ps5LinkEncodeSecret(credentials.refreshToken);
        const auto account = Ps5LinkEncodeSecret(credentials.accountId);
        active.default_settings.sync();
        if(access.isEmpty() || refresh.isEmpty() || account.isEmpty() || active.GetCurrentProfile() != profile)
            return 1;
        active.settings.setValue("settings/psn_auth_token", access);
        active.settings.setValue("settings/psn_refresh_token", refresh);
        active.settings.setValue("settings/psn_account_id", account);
        active.SetPsnAuthTokenExpiry(credentials.expiry);
        active.settings.sync();
        return active.settings.status() == QSettings::NoError ? 0 : 1;
    }

    if(operation != "register")
        return 2;
    const auto host = request.value("Host").toString().trimmed();
    const auto pin = request.value("Pin").toString();
    auto account = request.value("Account").toString().trimmed();
    if(account.isEmpty())
        account = active.GetPsnAccountId();
    const auto accountBytes = QByteArray::fromBase64Encoding(account.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if(host.isEmpty() || host.size() > 253 || host.contains(QChar::Null) || host.contains(QRegularExpression(R"([/\\\s])"))
        || !QRegularExpression("^[0-9]{8}$").match(pin).hasMatch() || pin.size() != 8
        || !accountBytes || accountBytes.decoded.size() != CHIAKI_PSN_ACCOUNT_ID_SIZE)
        return 2;

    ChiakiRegistInfo info{};
    const auto hostBytes = host.toUtf8();
    info.host = hostBytes.constData();
    info.target = request.value("Ps5").toBool(true) ? CHIAKI_TARGET_PS5_1 : CHIAKI_TARGET_PS4_10;
    info.pin = pin.toUInt();
    memcpy(info.psn_account_id, accountBytes.decoded.constData(), CHIAKI_PSN_ACCOUNT_ID_SIZE);
    ChiakiRegist registration{};
    ChiakiLog log;
    chiaki_log_init(&log, 0, nullptr, nullptr);

    struct Result
    {
        QEventLoop *loop;
        std::optional<ChiakiRegisteredHost> host;
    } result{&loop, {}};
    const auto callback = [](ChiakiRegistEvent *event, void *user) {
        auto *result = static_cast<Result *>(user);
        if(event->type == CHIAKI_REGIST_EVENT_TYPE_FINISHED_SUCCESS)
            result->host = *event->registered_host;
        QMetaObject::invokeMethod(result->loop, &QEventLoop::quit, Qt::QueuedConnection);
    };
    if(chiaki_regist_start(&registration, &log, &info, callback, &result) != CHIAKI_ERR_SUCCESS)
        return 6;
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    deadline.start(25000);
    loop.exec();
    chiaki_regist_stop(&registration);
    chiaki_regist_fini(&registration);
#ifdef _WIN32
    CloseHandle(registration.thread.thread);
#endif
    active.default_settings.sync();
    if(!result.host || active.GetCurrentProfile() != profile)
        return 6;

    active.LoadRegisteredHosts();
    active.LoadManualHosts();
    const RegisteredHost registered(*result.host);
    active.AddRegisteredHost(registered);
    auto manual = active.GetManualHosts();
    auto existing = std::find_if(manual.begin(), manual.end(), [&](const ManualHost &entry) {
        return entry.GetHost() == host;
    });
    ManualHost connection = existing != manual.end() ? *existing : ManualHost();
    connection.SetHost(host);
    connection.Register(registered);
    active.SetManualHost(connection);
    active.SetAutoConnectHost(QByteArray(reinterpret_cast<const char *>(registered.GetServerMAC().GetMAC()), 6));
    active.settings.sync();
    return active.settings.status() == QSettings::NoError ? 0 : 1;
}

#endif

bool Settings::ExportSettings(QString filepath)
{
	// append ini if not already added
	QFileInfo info(filepath);
	if(info.suffix().isEmpty())
		filepath += ".ini";
	QSettings settings_backup(filepath, QSettings::IniFormat);
	settings_backup.clear();
	SaveRegisteredHosts(&settings_backup);
	SaveHiddenHosts(&settings_backup);
	SaveManualHosts(&settings_backup);
	SaveControllerMappings(&settings_backup);
    QStringList keys = settings.allKeys();
    for( QStringList::iterator i = keys.begin(); i != keys.end(); i++ )
    {
        settings_backup.setValue( *i, settings.value( *i ) );
    }
	// set hw decoder to auto since it's recommended and a platform specific decoder could cause a crash if imported on another platform
	settings_backup.setValue("settings/hw_decoder", "auto");
	settings_backup.setValue("settings/this_profile", GetCurrentProfile());
	settings_backup.sync();
	return settings_backup.status() == QSettings::NoError;
}


void Settings::ExportPlaceboSettings(QString filepath)
{
	// append ini if not already added
	QFileInfo info(filepath);
	if(info.suffix().isEmpty())
		filepath += ".ini";
	// create file if it doesn't exist
	QFile file(filepath);
	if(!file.open(QIODevice::ReadWrite))
	{
		qWarning("Settings::ExportPlaceboSettings: failed to open %s", qPrintable(filepath));
		return;
	}
	file.close();
	QSettings settings_backup(filepath, QSettings::IniFormat);
    QStringList keys = placebo_settings.allKeys();
    for( QStringList::iterator i = keys.begin(); i != keys.end(); i++ )
    {
        settings_backup.setValue( *i, placebo_settings.value( *i ) );
    }
}

QMap<QString, QString> Settings::GetPlaceboValues()
{
	placebo_settings.beginGroup("placebo_settings");
	QStringList keys = placebo_settings.allKeys();
	keys.removeOne("version");
	QMap<QString, QString> placeboMap;
	foreach (const QString &key, keys)
	{
		placeboMap.insert(key, placebo_settings.value(key).toString());
	}
	placebo_settings.endGroup();
	return placeboMap;
}

bool Settings::ImportSettings(QString filepath, const QString &destinationProfile)
{
	QSettings settings_backup(filepath, QSettings::IniFormat);
	const auto isSecretKey = [](const QString &key) {
		if(key == QLatin1String("settings/psn_auth_token")
			|| key == QLatin1String("settings/psn_refresh_token")
			|| key == QLatin1String("settings/psn_account_id"))
			return true;
		if(key.startsWith(QLatin1String("registered_hosts/")))
		{
			return key.endsWith(QLatin1String("/rp_regist_key"))
				|| key.endsWith(QLatin1String("/rp_key"))
				|| key.endsWith(QLatin1String("/ap_key"))
				|| key.endsWith(QLatin1String("/console_pin"));
		}
		return false;
	};
	const auto canImportKeys = [&]() {
		const QStringList keys = settings_backup.allKeys();
		if(keys.isEmpty())
			return false;
		int undecryptableSecrets = 0;
		for(const QString &key : keys)
		{
			if(!isSecretKey(key))
				continue;
			const QVariant val = settings_backup.value(key);
			if(val.toByteArray().isEmpty())
				continue;
			if(Ps5LinkIsSecretProtected(val)
				&& Ps5LinkGetSecret(settings_backup, key, QMetaType::fromType<QByteArray>()).toByteArray().isEmpty())
			{
				++undecryptableSecrets;
			}
		}
		if(undecryptableSecrets > 0)
		{
			qWarning("PS5Link ImportSettings: rejected import because %d DPAPI-protected credential(s) came from another Windows account/PC and could not be decrypted. Existing profile was preserved.", undecryptableSecrets);
			return false;
		}
		const int hostCount = settings_backup.beginReadArray("registered_hosts");
		bool hostsValid = true;
		for(int i = 0; i < hostCount; ++i)
		{
			settings_backup.setArrayIndex(i);
			const auto getSecretBytes = [&](const QString &subKey) {
				const QVariant v = settings_backup.value(subKey);
				if(Ps5LinkIsSecretProtected(v))
					return Ps5LinkGetSecret(settings_backup, subKey, QMetaType::fromType<QByteArray>()).toByteArray();
				return v.toByteArray();
			};
			if(getSecretBytes(QStringLiteral("rp_regist_key")).isEmpty()
				|| getSecretBytes(QStringLiteral("rp_key")).isEmpty())
			{
				hostsValid = false;
				break;
			}
		}
		settings_backup.endArray();
		if(!hostsValid)
		{
			qWarning("PS5Link ImportSettings: rejected import because a registered host entry is missing required registration keys. Existing profile was preserved.");
			return false;
		}
		return true;
	};
	if(!canImportKeys() || settings_backup.status() != QSettings::NoError)
		return false;

	QMap<QString, QVariant> values;
	for(const QString &key : settings_backup.allKeys())
	{
		const QVariant val = settings_backup.value(key);
#ifdef PS5LINK_BUILD
		if(isSecretKey(key) && !val.toByteArray().isEmpty() && !Ps5LinkIsSecretProtected(val))
		{
			// Stage conversion in memory before touching the destination profile.
			const auto encoded = Ps5LinkEncodeSecret(val);
			if(encoded.isEmpty())
				return false;
			values.insert(key, encoded);
		}
		else
#endif
			values.insert(key, val);
	}
	const auto copyImportedKeys = [&](QSettings &dst) {
		dst.clear();
		for(auto it = values.constBegin(); it != values.constEnd(); ++it)
			dst.setValue(it.key(), it.value());
		dst.sync();
		return dst.status() == QSettings::NoError;
	};

	QString profile = destinationProfile.isEmpty() ? settings_backup.value("settings/this_profile").toString() : destinationProfile;
	if(!IsValidProfileName(profile))
	{
		qWarning("PS5Link ImportSettings: rejected invalid profile name.");
		return false;
	}

	if(profile.isEmpty())
	{
		if(!copyImportedKeys(settings))
			return false;
		LoadRegisteredHosts(&settings);
		LoadHiddenHosts(&settings);
		LoadManualHosts(&settings);
		LoadControllerMappings(&settings);
		MigrateLegacyFrameMixerSetting(&settings, &placebo_settings, nullptr, true);
		emit RegisteredHostsUpdated();
		SetCurrentProfile(std::move(profile));
	}
	else
	{
		QSettings profile_settings(QSettings::defaultFormat(), QSettings::UserScope, QCoreApplication::organizationName(), QStringLiteral("%1-%2").arg(QCoreApplication::applicationName(), profile));
		if(!copyImportedKeys(profile_settings))
			return false;
		LoadRegisteredHosts(&profile_settings);
		LoadHiddenHosts(&profile_settings);
		LoadManualHosts(&profile_settings);
		LoadControllerMappings(&profile_settings);
		MigrateLegacyFrameMixerSetting(&profile_settings, &placebo_settings, nullptr, true);
		emit RegisteredHostsUpdated();
		SetCurrentProfile(std::move(profile));
	}
	default_settings.sync();
	return default_settings.status() == QSettings::NoError;
}

void Settings::ImportPlaceboSettings(QString filepath)
{
	QSettings settings_backup(filepath, QSettings::IniFormat);
	placebo_settings.clear();
	QStringList keys = settings_backup.allKeys();
	for( QStringList::iterator i = keys.begin(); i != keys.end(); i++ )
	{
		placebo_settings.setValue( *i, settings_backup.value( *i ) );
	}
	MigrateLegacyFrameMixerSetting(&settings, &placebo_settings, nullptr, true);
}

uint32_t Settings::GetLogLevelMask()
{
	uint32_t mask = CHIAKI_LOG_ALL;
	if(!GetLogVerbose())
		mask &= ~CHIAKI_LOG_VERBOSE;
	return mask;
}

namespace {
#ifdef PS5LINK_BUILD
constexpr auto clientGeometryKey = "settings/console_window_geometry";
#else
constexpr auto clientGeometryKey = "settings/geometry";
#endif
}

QRect Settings::GetGeometry() const
{
	return settings.value(clientGeometryKey, QRect()).toRect();
}

void Settings::SetGeometry(QRect geometry)
{
	settings.setValue(clientGeometryKey, geometry);
}

QRect Settings::GetStreamGeometry() const
{
	return settings.value("settings/stream_geometry", QRect()).toRect();
}

void Settings::SetStreamGeometry(QRect geometry)
{
	settings.setValue("settings/stream_geometry", geometry);
}

static const QMap<RumbleHapticsIntensity, QString> intensities = {
	{ RumbleHapticsIntensity::Off, "Off" },
	{ RumbleHapticsIntensity::VeryWeak, "Very weak"},
	{ RumbleHapticsIntensity::Weak, "Weak" },
	{ RumbleHapticsIntensity::Normal, "Normal" },
	{ RumbleHapticsIntensity::Strong, "Strong" },
	{ RumbleHapticsIntensity::VeryStrong, "Very Strong" }
};

static const RumbleHapticsIntensity intensity_default = RumbleHapticsIntensity::Normal;

RumbleHapticsIntensity Settings::GetRumbleHapticsIntensity() const
{
	auto s = settings.value("settings/rumble_haptics_intensity", intensities[intensity_default]).toString();
	return intensities.key(s, intensity_default);
}

void Settings::SetRumbleHapticsIntensity(RumbleHapticsIntensity intensity)
{
	settings.setValue("settings/rumble_haptics_intensity", intensities[intensity]);
}

static const QMap<ChiakiVideoResolutionPreset, QString> resolutions = {
	{ CHIAKI_VIDEO_RESOLUTION_PRESET_360p, "360p" },
	{ CHIAKI_VIDEO_RESOLUTION_PRESET_540p, "540p" },
	{ CHIAKI_VIDEO_RESOLUTION_PRESET_720p, "720p" },
	{ CHIAKI_VIDEO_RESOLUTION_PRESET_1080p, "1080p" }
};

static const ChiakiVideoResolutionPreset resolution_default_ps4 = CHIAKI_VIDEO_RESOLUTION_PRESET_720p;
static const ChiakiVideoResolutionPreset resolution_default_ps5_local = CHIAKI_VIDEO_RESOLUTION_PRESET_1080p;
static const ChiakiVideoResolutionPreset resolution_default_ps5_remote = CHIAKI_VIDEO_RESOLUTION_PRESET_720p;

ChiakiVideoResolutionPreset Settings::GetResolutionLocalPS4() const
{
	auto s = settings.value("settings/resolution_local_ps4", resolutions[resolution_default_ps4]).toString();
	return resolutions.key(s, resolution_default_ps4);
}

ChiakiVideoResolutionPreset Settings::GetResolutionRemotePS4() const
{
	auto s = settings.value("settings/resolution_remote_ps4", resolutions[resolution_default_ps4]).toString();
	return resolutions.key(s, resolution_default_ps4);
}

ChiakiVideoResolutionPreset Settings::GetResolutionLocalPS5() const
{
	if(qEnvironmentVariableIsSet("PS5LINK_LSFG_FPS"))
		return CHIAKI_VIDEO_RESOLUTION_PRESET_1080p;
	auto s = settings.value("settings/resolution_local_ps5", resolutions[resolution_default_ps5_local]).toString();
	return resolutions.key(s, resolution_default_ps5_local);
}

ChiakiVideoResolutionPreset Settings::GetResolutionRemotePS5() const
{
	if(qEnvironmentVariableIsSet("PS5LINK_LSFG_FPS"))
		return CHIAKI_VIDEO_RESOLUTION_PRESET_1080p;
	auto s = settings.value("settings/resolution_remote_ps5", resolutions[resolution_default_ps5_remote]).toString();
	return resolutions.key(s, resolution_default_ps5_remote);
}

void Settings::SetResolutionLocalPS4(ChiakiVideoResolutionPreset resolution)
{
	settings.setValue("settings/resolution_local_ps4", resolutions[resolution]);
}

void Settings::SetResolutionRemotePS4(ChiakiVideoResolutionPreset resolution)
{
	settings.setValue("settings/resolution_remote_ps4", resolutions[resolution]);
}

void Settings::SetResolutionLocalPS5(ChiakiVideoResolutionPreset resolution)
{
	settings.setValue("settings/resolution_local_ps5", resolutions[resolution]);
}

void Settings::SetResolutionRemotePS5(ChiakiVideoResolutionPreset resolution)
{
	settings.setValue("settings/resolution_remote_ps5", resolutions[resolution]);
}

static const QMap<ChiakiVideoFPSPreset, int> fps_values = {
	{ CHIAKI_VIDEO_FPS_PRESET_30, 30 },
	{ CHIAKI_VIDEO_FPS_PRESET_60, 60 }
};

static const ChiakiVideoFPSPreset fps_default = CHIAKI_VIDEO_FPS_PRESET_60;

ChiakiVideoFPSPreset Settings::GetFPSLocalPS4() const
{
	auto v = settings.value("settings/fps_local_ps4", fps_values[fps_default]).toInt();
	return fps_values.key(v, fps_default);
}

ChiakiVideoFPSPreset Settings::GetFPSRemotePS4() const
{
	auto v = settings.value("settings/fps_remote_ps4", fps_values[fps_default]).toInt();
	return fps_values.key(v, fps_default);
}

ChiakiVideoFPSPreset Settings::GetFPSLocalPS5() const
{
	if(qEnvironmentVariableIsSet("PS5LINK_LSFG_FPS"))
		return qEnvironmentVariableIntValue("PS5LINK_LSFG_FPS") == 30 ? CHIAKI_VIDEO_FPS_PRESET_30 : CHIAKI_VIDEO_FPS_PRESET_60;
	auto v = settings.value("settings/fps_local_ps5", fps_values[fps_default]).toInt();
	return fps_values.key(v, fps_default);
}

ChiakiVideoFPSPreset Settings::GetFPSRemotePS5() const
{
	if(qEnvironmentVariableIsSet("PS5LINK_LSFG_FPS"))
		return qEnvironmentVariableIntValue("PS5LINK_LSFG_FPS") == 30 ? CHIAKI_VIDEO_FPS_PRESET_30 : CHIAKI_VIDEO_FPS_PRESET_60;
	auto v = settings.value("settings/fps_remote_ps5", fps_values[fps_default]).toInt();
	return fps_values.key(v, fps_default);
}

void Settings::SetFPSLocalPS4(ChiakiVideoFPSPreset fps)
{
	settings.setValue("settings/fps_local_ps4", fps_values[fps]);
}

void Settings::SetFPSRemotePS4(ChiakiVideoFPSPreset fps)
{
	settings.setValue("settings/fps_remote_ps4", fps_values[fps]);
}

void Settings::SetFPSLocalPS5(ChiakiVideoFPSPreset fps)
{
	settings.setValue("settings/fps_local_ps5", fps_values[fps]);
}

void Settings::SetFPSRemotePS5(ChiakiVideoFPSPreset fps)
{
	settings.setValue("settings/fps_remote_ps5", fps_values[fps]);
}

unsigned int Settings::GetBitrateLocalPS4() const
{
	return settings.value("settings/bitrate_local_ps4", 0).toUInt();
}

unsigned int Settings::GetBitrateRemotePS4() const
{
	return settings.value("settings/bitrate_remote_ps4", 0).toUInt();
}

unsigned int Settings::GetBitrateLocalPS5() const
{
	return settings.value("settings/bitrate_local_ps5", 0).toUInt();
}

unsigned int Settings::GetBitrateRemotePS5() const
{
	return settings.value("settings/bitrate_remote_ps5", 0).toUInt();
}

void Settings::SetBitrateLocalPS4(unsigned int bitrate)
{
	settings.setValue("settings/bitrate_local_ps4", bitrate);
}

void Settings::SetBitrateRemotePS4(unsigned int bitrate)
{
	settings.setValue("settings/bitrate_remote_ps4", bitrate);
}

void Settings::SetBitrateLocalPS5(unsigned int bitrate)
{
	settings.setValue("settings/bitrate_local_ps5", bitrate);
}

void Settings::SetBitrateRemotePS5(unsigned int bitrate)
{
	settings.setValue("settings/bitrate_remote_ps5", bitrate);
}

static const QMap<ChiakiCodec, QString> codecs = {
	{ CHIAKI_CODEC_H264, "h264" },
	{ CHIAKI_CODEC_H265, "h265" },
	{ CHIAKI_CODEC_H265_HDR, "h265_hdr" }
};

static const ChiakiCodec codec_default_ps5 = CHIAKI_CODEC_H265;
static const ChiakiCodec codec_default_ps4 = CHIAKI_CODEC_H264;

static ChiakiCodec clampCodecForBackend(RenderBackend backend, ChiakiCodec codec, bool dx12_enabled = false)
{
	if (backend == RenderBackend::OpenGL && !dx12_enabled && codec == CHIAKI_CODEC_H265_HDR)
		return CHIAKI_CODEC_H265;
	return codec;
}

ChiakiCodec Settings::GetCodecPS4() const
{
	auto v = settings.value("settings/codec_ps4", codecs[codec_default_ps4]).toString();
	auto codec = codecs.key(v, codec_default_ps4);
	return codec;
}

ChiakiCodec Settings::GetCodecLocalPS5() const
{
	auto v = settings.value("settings/codec_local_ps5", codecs[codec_default_ps5]).toString();
	auto codec = codecs.key(v, codec_default_ps5);
#ifdef PS5LINK_BUILD
	return clampCodecForBackend(GetRenderBackend(), codec, GetDx12Enabled());
#else
	return clampCodecForBackend(GetRenderBackend(), codec);
#endif
}

ChiakiCodec Settings::GetCodecRemotePS5() const
{
	auto v = settings.value("settings/codec_remote_ps5", codecs[codec_default_ps5]).toString();
	auto codec = codecs.key(v, codec_default_ps5);
#ifdef PS5LINK_BUILD
	return clampCodecForBackend(GetRenderBackend(), codec, GetDx12Enabled());
#else
	return clampCodecForBackend(GetRenderBackend(), codec);
#endif
}

void Settings::SetCodecPS4(ChiakiCodec codec)
{
	settings.setValue("settings/codec_ps4", codecs[codec]);
}

void Settings::SetCodecLocalPS5(ChiakiCodec codec)
{
	settings.setValue("settings/codec_local_ps5", codecs[codec]);
}

void Settings::SetCodecRemotePS5(ChiakiCodec codec)
{
	settings.setValue("settings/codec_remote_ps5", codecs[codec]);
}

unsigned int Settings::GetAudioBufferSizeDefault() const
{
	return 9600;
}

unsigned int Settings::GetAudioBufferSizeRaw() const
{
	return settings.value("settings/audio_buffer_size", 0).toUInt();
}

static const QMap<Decoder, QString> decoder_values = {
	{ Decoder::Ffmpeg, "ffmpeg" },
	{ Decoder::Pi, "pi" }
};

static const Decoder decoder_default = Decoder::Pi;

Decoder Settings::GetDecoder() const
{
#if CHIAKI_LIB_ENABLE_PI_DECODER
	auto v = settings.value("settings/decoder", decoder_values[decoder_default]).toString();
	return decoder_values.key(v, decoder_default);
#else
	return Decoder::Ffmpeg;
#endif
}

void Settings::SetDecoder(Decoder decoder)
{
	settings.setValue("settings/decoder", decoder_values[decoder]);
}

static const QMap<PlaceboPreset, QString> placebo_preset_values = {
	{ PlaceboPreset::Fast, "fast" },
	{ PlaceboPreset::Default, "default" },
	{ PlaceboPreset::HighQuality, "high_quality" },
	{ PlaceboPreset::HighQualitySpatial, "high_quality_spatial" },
	{ PlaceboPreset::HighQualityAdvancedSpatial, "high_quality_advanced_spatial" },
	{ PlaceboPreset::Custom, "custom" }
};

static const PlaceboPreset placebo_preset_default = PlaceboPreset::HighQuality;

PlaceboPreset Settings::GetPlaceboPreset() const
{
	auto v = settings.value("settings/placebo_preset", placebo_preset_values[placebo_preset_default]).toString();
	return placebo_preset_values.key(v, placebo_preset_default);
}

void Settings::SetPlaceboPreset(PlaceboPreset preset)
{
	settings.setValue("settings/placebo_preset", placebo_preset_values[preset]);
}

static const QMap<RenderBackend, QString> render_backend_values = {
	{ RenderBackend::Vulkan, "vulkan" },
	{ RenderBackend::OpenGL, "opengl" },
};

static const RenderBackend render_backend_default = RenderBackend::Vulkan;

RenderBackend Settings::GetRenderBackend() const
{
	auto v = settings.value("settings/render_backend", render_backend_values[render_backend_default]).toString();
	return render_backend_values.key(v, render_backend_default);
}

void Settings::SetRenderBackend(RenderBackend backend)
{
	if (GetRenderBackend() == backend)
		 return;

	settings.setValue("settings/render_backend",
			    render_backend_values.value(backend, render_backend_values[render_backend_default]));
}

void Settings::Sync()
{
	settings.sync();
	default_settings.sync();
	placebo_settings.sync();
}

float Settings::GetZoomFactor() const
{
	return settings.value("settings/zoom_factor", -1).toFloat();
}

void Settings::SetZoomFactor(float factor)
{
	settings.setValue("settings/zoom_factor", QString("%1").arg(factor, 0, 'f', 2));
}

float Settings::GetPacketLossReportedMax() const
{
	if (settings.contains("settings/packet_loss_reported_max"))
		return settings.value("settings/packet_loss_reported_max").toFloat();
	if (settings.contains("settings/packet_loss_max"))
		return settings.value("settings/packet_loss_max").toFloat();
	return 0.05f;
}

void Settings::SetPacketLossReportedMax(float reported_max)
{
	settings.setValue("settings/packet_loss_reported_max", QString("%1").arg(reported_max, 0, 'f', 2));
}

static const QMap<WindowType, QString> window_type_values = {
	{ WindowType::SelectedResolution, "Selected Resolution" },
	{ WindowType::CustomResolution, "Custom Resolution"},
	{ WindowType::AdjustableResolution, "Adjust Manually"},
	{ WindowType::Fullscreen, "Fullscreen" },
	{ WindowType::Zoom, "Zoom" },
	{ WindowType::Stretch, "Stretch" }
};

WindowType Settings::GetWindowType() const
{
	auto v = settings.value("settings/window_type", window_type_values[WindowType::Fullscreen]).toString();
	return window_type_values.key(v, WindowType::Fullscreen);
}

void Settings::SetWindowType(WindowType type)
{
	settings.setValue("settings/window_type", window_type_values[type]);
}

uint Settings::GetCustomResolutionWidth() const
{
	return settings.value("settings/custom_resolution_width", 1920).toUInt();
}

void Settings::SetCustomResolutionWidth(uint width)
{
	settings.setValue("settings/custom_resolution_width", width);
}

uint Settings::GetCustomResolutionHeight() const
{
	return settings.value("settings/custom_resolution_length", 1080).toUInt();
}

void Settings::SetCustomResolutionHeight(uint length)
{
	settings.setValue("settings/custom_resolution_length", length);
}

RegisteredHost Settings::GetAutoConnectHost() const
{
	const QByteArray mac = settings.value("settings/auto_connect_mac").toByteArray();
	return GetRegisteredHost(mac.size() == 6 ? HostMAC((const uint8_t *)mac.constData()) : HostMAC());
}

void Settings::SetAutoConnectHost(const QByteArray &mac)
{
	settings.setValue("settings/auto_connect_mac", mac);
}

QString Settings::GetHardwareDecoder() const
{
	return settings.value("settings/hw_decoder", "auto").toString();
}

void Settings::SetHardwareDecoder(const QString &hw_decoder)
{
	settings.setValue("settings/hw_decoder", hw_decoder);
}

int Settings::GetAudioVolume() const
{
	return settings.value("settings/audio_volume", SDL_MIX_MAXVOLUME).toInt();
}

void Settings::SetAudioVolume(int volume)
{
	settings.setValue("settings/audio_volume", volume);
}

unsigned int Settings::GetAudioBufferSize() const
{
	unsigned int v = GetAudioBufferSizeRaw();
	return v ? v : GetAudioBufferSizeDefault();
}

QString Settings::GetAudioOutDevice() const
{
	return settings.value("settings/audio_out_device").toString();
}

QString Settings::GetAudioInDevice() const
{
	return settings.value("settings/audio_in_device").toString();
}

void Settings::SetAudioOutDevice(QString device_name)
{
	settings.setValue("settings/audio_out_device", device_name);
}

void Settings::SetAudioInDevice(QString device_name)
{
	settings.setValue("settings/audio_in_device", device_name);
}

void Settings::SetAudioBufferSize(unsigned int size)
{
	settings.setValue("settings/audio_buffer_size", size);
}

unsigned int Settings::GetWifiDroppedNotif() const
{
	return settings.value("settings/wifi_dropped_notif_percent", 3).toUInt();
}

void Settings::SetWifiDroppedNotif(unsigned int percent)
{
	settings.setValue("settings/wifi_dropped_notif_percent", percent);
}

bool Settings::GetPortGuessingEnabled() const
{
	return settings.value("settings/port_guessing_enabled", false).toBool();
}

void Settings::SetPortGuessingEnabled(bool enabled)
{
	settings.setValue("settings/port_guessing_enabled", enabled);
}

int Settings::GetPortGuessCount() const
{
	return settings.value("settings/port_guessing_count", PORT_GUESS_COUNT_DEFAULT).toInt();
}

void Settings::SetPortGuessCount(int count)
{
	if(count < 0)
		count = 0;
	settings.setValue("settings/port_guessing_count", count);
}

int Settings::GetPortGuessSocketCount() const
{
	return settings.value("settings/port_guessing_socket_count", PORT_GUESS_SOCKS_DEFAULT).toInt();
}

void Settings::SetPortGuessSocketCount(int count)
{
	if(count < 0)
		count = 0;
	settings.setValue("settings/port_guessing_socket_count", count);
}

#if CHIAKI_GUI_ENABLE_SPEEX

bool Settings::GetSpeechProcessingEnabled() const
{
	return settings.value("settings/enable_speech_processing", false).toBool();
}

int Settings::GetNoiseSuppressLevel() const
{
	return settings.value("settings/noise_suppress_level", 6).toInt();
}

int Settings::GetEchoSuppressLevel() const
{
	return settings.value("settings/echo_suppress_level", 30).toInt();
}

void Settings::SetSpeechProcessingEnabled(bool enabled)
{
	settings.setValue("settings/enable_speech_processing", enabled);
}

void Settings::SetNoiseSuppressLevel(int reduceby)
{
	settings.setValue("settings/noise_suppress_level", reduceby);
}

void Settings::SetEchoSuppressLevel(int reduceby)
{
	settings.setValue("settings/echo_suppress_level", reduceby);
}
#endif

QString Settings::GetPsnAuthToken() const
{
	return Ps5LinkGetSecret(settings, "settings/psn_auth_token", QMetaType::fromType<QString>()).toString();
}

void Settings::SetPsnAuthToken(QString auth_token)
{
	Ps5LinkSetSecret(settings, "settings/psn_auth_token", auth_token);
}

QString Settings::GetPsnRefreshToken() const
{
	return Ps5LinkGetSecret(settings, "settings/psn_refresh_token", QMetaType::fromType<QString>()).toString();
}

void Settings::SetPsnRefreshToken(QString refresh_token)
{
	Ps5LinkSetSecret(settings, "settings/psn_refresh_token", refresh_token);
}

QString Settings::GetPsnAuthTokenExpiry() const
{
	return settings.value("settings/psn_auth_token_expiry").toString();
}

void Settings::SetPsnAuthTokenExpiry(QString expiry_date)
{
	settings.setValue("settings/psn_auth_token_expiry", expiry_date);
}

QString Settings::GetCurrentProfile() const
{
	return default_settings.value("settings/current_profile").toString();
}

void Settings::SetCurrentProfile(QString profile)
{
	if(!profile.isEmpty() && !profiles.contains(profile))
	{
		profiles.append(profile);
		SaveProfiles();
		emit ProfilesUpdated();
	}
	default_settings.setValue("settings/current_profile", profile);
	emit CurrentProfileChanged();
}

bool Settings::GetKeyboardEnabled() const
{
	return settings.value("settings/keyboard_enabled", true).toBool();
}
void Settings::SetKeyboardEnabled(bool enabled)
{
	settings.setValue("settings/keyboard_enabled", enabled);
}

bool Settings::GetMouseTouchEnabled() const
{
	return settings.value("settings/mouse_touch_enabled", true).toBool();
}
void Settings::SetMouseTouchEnabled(bool enabled)
{
	settings.setValue("settings/mouse_touch_enabled", enabled);
}


bool Settings::GetDpadTouchEnabled() const
{
	return settings.value("settings/dpad_touch_enabled", true).toBool();
}

void Settings::SetDpadTouchEnabled(bool enabled)
{
	settings.setValue("settings/dpad_touch_enabled", enabled);
}

uint16_t Settings::GetDpadTouchIncrement() const
{
	return settings.value("settings/dpad_touch_increment", 30).toUInt();
}

void Settings::SetDpadTouchIncrement(uint16_t increment)
{
	settings.setValue("settings/dpad_touch_increment", increment);
}

uint Settings::GetDpadTouchShortcut1() const {
	return settings.value("settings/dpad_touch_shortcut1", 9).toUInt();
}
void Settings::SetDpadTouchShortcut1(uint button) {
	settings.setValue("settings/dpad_touch_shortcut1", button);
}

uint Settings::GetDpadTouchShortcut2() const {
	return settings.value("settings/dpad_touch_shortcut2", 10).toUInt();
}
void Settings::SetDpadTouchShortcut2(uint button) {
	settings.setValue("settings/dpad_touch_shortcut2", button);
}

uint Settings::GetDpadTouchShortcut3() const {
	return settings.value("settings/dpad_touch_shortcut3", 7).toUInt();
}
void Settings::SetDpadTouchShortcut3(uint button) {
	settings.setValue("settings/dpad_touch_shortcut3", button);
}

uint Settings::GetDpadTouchShortcut4() const {
	return settings.value("settings/dpad_touch_shortcut4", 0).toUInt();
}
void Settings::SetDpadTouchShortcut4(uint button) {
	settings.setValue("settings/dpad_touch_shortcut4", button);
}

bool Settings::GetStreamMenuEnabled() const
{
	return settings.value("settings/stream_menu_enabled", true).toBool();
}

void Settings::SetStreamMenuEnabled(bool enabled)
{
	settings.setValue("settings/stream_menu_enabled", enabled);
}

uint Settings::GetStreamMenuShortcut1() const {
	return settings.value("settings/stream_menu_shortcut1", 9).toUInt();
}
void Settings::SetStreamMenuShortcut1(uint button) {
	settings.setValue("settings/stream_menu_shortcut1", button);
}

uint Settings::GetStreamMenuShortcut2() const {
	return settings.value("settings/stream_menu_shortcut2", 10).toUInt();
}
void Settings::SetStreamMenuShortcut2(uint button) {
	settings.setValue("settings/stream_menu_shortcut2", button);
}

uint Settings::GetStreamMenuShortcut3() const {
	return settings.value("settings/stream_menu_shortcut3", 11).toUInt();
}
void Settings::SetStreamMenuShortcut3(uint button) {
	settings.setValue("settings/stream_menu_shortcut3", button);
}

uint Settings::GetStreamMenuShortcut4() const {
	return settings.value("settings/stream_menu_shortcut4", 12).toUInt();
}
void Settings::SetStreamMenuShortcut4(uint button) {
	settings.setValue("settings/stream_menu_shortcut4", button);
}

QString Settings::GetPsnAccountId() const
{
	return Ps5LinkGetSecret(settings, "settings/psn_account_id", QMetaType::fromType<QString>()).toString();
}

void Settings::SetPsnAccountId(QString account_id)
{
	Ps5LinkSetSecret(settings, "settings/psn_account_id", account_id);
}

ChiakiConnectVideoProfile Settings::GetVideoProfileLocalPS4()
{
	ChiakiConnectVideoProfile profile = {};
	chiaki_connect_video_profile_preset(&profile, GetResolutionLocalPS4(), GetFPSLocalPS4());
	unsigned int bitrate = GetBitrateLocalPS4();
	if(bitrate)
		profile.bitrate = bitrate;
	profile.codec = GetCodecPS4();
	return profile;
}

ChiakiConnectVideoProfile Settings::GetVideoProfileRemotePS4()
{
	ChiakiConnectVideoProfile profile = {};
	chiaki_connect_video_profile_preset(&profile, GetResolutionRemotePS4(), GetFPSRemotePS4());
	unsigned int bitrate = GetBitrateRemotePS4();
	if(bitrate)
		profile.bitrate = bitrate;
	profile.codec = GetCodecPS4();
	return profile;
}

ChiakiConnectVideoProfile Settings::GetVideoProfileLocalPS5()
{
	ChiakiConnectVideoProfile profile = {};
	chiaki_connect_video_profile_preset(&profile, GetResolutionLocalPS5(), GetFPSLocalPS5());
	unsigned int bitrate = GetBitrateLocalPS5();
	if(bitrate)
		profile.bitrate = bitrate;
	profile.codec = GetCodecLocalPS5();
	return profile;
}

ChiakiConnectVideoProfile Settings::GetVideoProfileRemotePS5()
{
	ChiakiConnectVideoProfile profile = {};
	chiaki_connect_video_profile_preset(&profile, GetResolutionRemotePS5(), GetFPSRemotePS5());
	unsigned int bitrate = GetBitrateRemotePS5();
	if(bitrate)
		profile.bitrate = bitrate;
	profile.codec = GetCodecRemotePS5();
	return profile;
}

static const QMap<DisconnectAction, QString> disconnect_action_values = {
	{ DisconnectAction::Ask, "ask" },
	{ DisconnectAction::AlwaysNothing, "nothing" },
	{ DisconnectAction::AlwaysSleep, "sleep" }
};

static const DisconnectAction disconnect_action_default = DisconnectAction::Ask;

DisconnectAction Settings::GetDisconnectAction()
{
	auto v = settings.value("settings/disconnect_action", disconnect_action_values[disconnect_action_default]).toString();
	return disconnect_action_values.key(v, disconnect_action_default);
}

void Settings::SetDisconnectAction(DisconnectAction action)
{
	settings.setValue("settings/disconnect_action", disconnect_action_values[action]);
}

static const QMap<SuspendAction, QString> suspend_action_values = {
	{ SuspendAction::Sleep, "sleep" },
	{ SuspendAction::Nothing, "nothing" },
};

static const SuspendAction suspend_action_default = SuspendAction::Nothing;

SuspendAction Settings::GetSuspendAction()
{
	auto v = settings.value("settings/suspend_action", suspend_action_values[suspend_action_default]).toString();
	return suspend_action_values.key(v, suspend_action_default);
}

void Settings::SetSuspendAction(SuspendAction action)
{
	settings.setValue("settings/suspend_action", suspend_action_values[action]);
}

int Settings::GetDisplayTargetContrast() const
{
	return settings.value("settings/display_target_contrast", 0).toInt();
}

void Settings::SetDisplayTargetContrast(int contrast)
{
	settings.setValue("settings/display_target_contrast", contrast);
}

int Settings::GetDisplayTargetPeak() const
{
	return settings.value("settings/display_target_peak", 0).toInt();
}

void Settings::SetDisplayTargetPeak(int peak)
{
	settings.setValue("settings/display_target_peak", peak);
}

int Settings::GetDisplayTargetTrc() const
{
	return settings.value("settings/display_target_trc", 0).toInt();
}

void Settings::SetDisplayTargetTrc(int trc)
{
	settings.setValue("settings/display_target_trc", trc);
}

int Settings::GetDisplayTargetPrim() const
{
	return settings.value("settings/display_target_prim", 0).toInt();
}

void Settings::SetDisplayTargetPrim(int prim)
{
	settings.setValue("settings/display_target_prim", prim);
}


static const QMap<PlaceboUpscaler, QString> placebo_upscaler_values = {
	{ PlaceboUpscaler::None, "none" },
	{ PlaceboUpscaler::Nearest, "nearest" },
	{ PlaceboUpscaler::Bilinear, "bilinear" },
	{ PlaceboUpscaler::Oversample, "oversample" },
	{ PlaceboUpscaler::Bicubic, "bicubic" },
	{ PlaceboUpscaler::Gaussian, "gaussian" },
	{ PlaceboUpscaler::CatmullRom, "catmull_rom" },
	{ PlaceboUpscaler::Lanczos, "lanczos" },
	{ PlaceboUpscaler::EwaLanczos, "ewa_lanczos" },
	{ PlaceboUpscaler::EwaLanczosSharp, "ewa_lanczossharp" },
	{ PlaceboUpscaler::EwaLanczos4Sharpest, "ewa_lanczos4sharpest" },
	{ PlaceboUpscaler::FSR, "fsr" },
	{ PlaceboUpscaler::FSRCNNX8, "fsrcnnx_x2_8_0_4_1" },
	{ PlaceboUpscaler::FSRCNNX16, "fsrcnnx_x2_16_0_4_1" },
};

static const PlaceboUpscaler placebo_upscaler_default = PlaceboUpscaler::EwaLanczosSharp;

PlaceboUpscaler Settings::GetPlaceboUpscaler() const
{
	auto v = placebo_settings.value("placebo_settings/upscaler", placebo_upscaler_values[placebo_upscaler_default]).toString();
	return placebo_upscaler_values.key(v, placebo_upscaler_default);
}

void Settings::SetPlaceboUpscaler(PlaceboUpscaler upscaler)
{
	placebo_settings.setValue("placebo_settings/upscaler", placebo_upscaler_values[upscaler]);
}

static const PlaceboUpscaler placebo_plane_upscaler_default = PlaceboUpscaler::None;

PlaceboUpscaler Settings::GetPlaceboPlaneUpscaler() const
{
	auto v = placebo_settings.value("placebo_settings/plane_upscaler", placebo_upscaler_values[placebo_plane_upscaler_default]).toString();
	return placebo_upscaler_values.key(v, placebo_plane_upscaler_default);
}

void Settings::SetPlaceboPlaneUpscaler(PlaceboUpscaler upscaler)
{
	placebo_settings.setValue("placebo_settings/plane_upscaler", placebo_upscaler_values[upscaler]);
}

static const QMap<PlaceboDownscaler, QString> placebo_downscaler_values = {
	{ PlaceboDownscaler::None, "none" },
	{ PlaceboDownscaler::Box, "box" },
	{ PlaceboDownscaler::Hermite, "hermite" },
	{ PlaceboDownscaler::Bilinear, "bilinear" },
	{ PlaceboDownscaler::Bicubic, "bicubic" },
	{ PlaceboDownscaler::Gaussian, "gaussian" },
	{ PlaceboDownscaler::CatmullRom, "catmull_rom" },
	{ PlaceboDownscaler::Mitchell, "mitchell" },
	{ PlaceboDownscaler::Lanczos, "lanczos" },
};

static const PlaceboDownscaler placebo_downscaler_default = PlaceboDownscaler::Hermite;

PlaceboDownscaler Settings::GetPlaceboDownscaler() const
{
	auto v = placebo_settings.value("placebo_settings/downscaler", placebo_downscaler_values[placebo_downscaler_default]).toString();
	return placebo_downscaler_values.key(v, placebo_downscaler_default);
}

void Settings::SetPlaceboDownscaler(PlaceboDownscaler downscaler)
{
	placebo_settings.setValue("placebo_settings/downscaler", placebo_downscaler_values[downscaler]);
}

static const PlaceboDownscaler placebo_plane_downscaler_default = PlaceboDownscaler::None;

PlaceboDownscaler Settings::GetPlaceboPlaneDownscaler() const
{
	auto v = placebo_settings.value("placebo_settings/plane_downscaler", placebo_downscaler_values[placebo_plane_downscaler_default]).toString();
	return placebo_downscaler_values.key(v, placebo_plane_downscaler_default);
}

void Settings::SetPlaceboPlaneDownscaler(PlaceboDownscaler downscaler)
{
	placebo_settings.setValue("placebo_settings/plane_downscaler", placebo_downscaler_values[downscaler]);
}

PlaceboFrameMixer Settings::GetPlaceboFrameMixer() const
{
	auto v = settings.value(frame_mixer_key, placebo_frame_mixer_values[placebo_frame_mixer_default]).toString().toLower();
	return placebo_frame_mixer_lookup.value(v, placebo_frame_mixer_default);
}

void Settings::SetPlaceboFrameMixer(PlaceboFrameMixer frame_mixer)
{
	settings.setValue(frame_mixer_key, placebo_frame_mixer_values[frame_mixer]);
}

bool Settings::GetPlaceboDeinterlaceEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/deinterlace", "no").toString().toLower();
	return value == "yes";
}

void Settings::SetPlaceboDeinterlaceEnabled(bool enabled)
{
	placebo_settings.setValue("placebo_settings/deinterlace", enabled ? "yes" : "no");
}

PlaceboDeinterlacePreset Settings::GetPlaceboDeinterlacePreset() const
{
	auto v = placebo_settings.value("placebo_settings/deinterlace_preset", placebo_deinterlace_preset_values[placebo_deinterlace_preset_default]).toString();
	return placebo_deinterlace_preset_lookup.value(v, placebo_deinterlace_preset_default);
}

void Settings::SetPlaceboDeinterlacePreset(PlaceboDeinterlacePreset preset)
{
	placebo_settings.setValue("placebo_settings/deinterlace_preset", placebo_deinterlace_preset_values[preset]);
}

PlaceboDeinterlaceAlgorithm Settings::GetPlaceboDeinterlaceAlgorithm() const
{
	auto v = placebo_settings.value("placebo_settings/deinterlace_algo", placebo_deinterlace_algo_values[placebo_deinterlace_algo_default]).toString();
	return placebo_deinterlace_algo_lookup.value(v, placebo_deinterlace_algo_default);
}

void Settings::SetPlaceboDeinterlaceAlgorithm(PlaceboDeinterlaceAlgorithm algorithm)
{
	placebo_settings.setValue("placebo_settings/deinterlace_algo", placebo_deinterlace_algo_values[algorithm]);
}

bool Settings::GetPlaceboDeinterlaceSkipSpatial() const
{
	QString value = placebo_settings.value("placebo_settings/deinterlace_skip_spatial", "no").toString().toLower();
	return value == "yes";
}

void Settings::SetPlaceboDeinterlaceSkipSpatial(bool skip)
{
	placebo_settings.setValue("placebo_settings/deinterlace_skip_spatial", skip ? "yes" : "no");
}

QString Settings::GetPlaceboDeinterlacePresetValue() const
{
	return placebo_settings.value("placebo_settings/deinterlace_preset", placebo_deinterlace_preset_values[placebo_deinterlace_preset_default]).toString();
}

QString Settings::GetPlaceboDeinterlaceAlgorithmValue() const
{
	return placebo_settings.value("placebo_settings/deinterlace_algo", placebo_deinterlace_algo_values[placebo_deinterlace_algo_default]).toString();
}

float Settings::GetPlaceboAntiringingStrength() const
{
	return placebo_settings.value("placebo_settings/antiringing_strength", 0.0).toFloat();
}

void Settings::SetPlaceboAntiringingStrength(float strength)
{
	placebo_settings.setValue("placebo_settings/antiringing_strength", QString("%1").arg(strength, 0, 'f', 2));
}

bool Settings::GetPlaceboDebandEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/deband", "yes").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboDebandEnabled(bool enabled)
{
	placebo_settings.setValue("placebo_settings/deband", enabled ? "yes" : "no");
}

static const QMap<PlaceboDebandPreset, QString> placebo_deband_preset_values = {
	{ PlaceboDebandPreset::None, "" },
	{ PlaceboDebandPreset::Default, "default" },
};

static const PlaceboDebandPreset placebo_deband_preset_default = PlaceboDebandPreset::None;

PlaceboDebandPreset Settings::GetPlaceboDebandPreset() const
{
	auto v = placebo_settings.value("placebo_settings/deband_preset", placebo_deband_preset_values[placebo_deband_preset_default]).toString();
	return placebo_deband_preset_values.key(v, placebo_deband_preset_default);
}

void Settings::SetPlaceboDebandPreset(PlaceboDebandPreset preset)
{
	if(placebo_deband_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/deband_preset");
	else
		placebo_settings.setValue("placebo_settings/deband_preset", placebo_deband_preset_values[preset]);
}

int Settings::GetPlaceboDebandIterations() const
{
	return placebo_settings.value("placebo_settings/deband_iterations", 1).toInt();
}

void Settings::SetPlaceboDebandIterations(int iterations)
{
	placebo_settings.setValue("placebo_settings/deband_iterations", iterations);
}

float Settings::GetPlaceboDebandThreshold() const
{
	return placebo_settings.value("placebo_settings/deband_threshold", 3.0).toFloat();
}

void Settings::SetPlaceboDebandThreshold(float threshold)
{
	placebo_settings.setValue("placebo_settings/deband_threshold",QString("%1").arg(threshold, 0, 'f', 1));
}

float Settings::GetPlaceboDebandRadius() const
{
	return placebo_settings.value("placebo_settings/deband_radius", 16.0).toFloat();
}

void Settings::SetPlaceboDebandRadius(float radius)
{
	placebo_settings.setValue("placebo_settings/deband_radius", QString("%1").arg(radius, 0, 'f', 1));
}

float Settings::GetPlaceboDebandGrain() const
{
	return placebo_settings.value("placebo_settings/deband_grain", 4.0).toFloat();
}

void Settings::SetPlaceboDebandGrain(float grain)
{
	placebo_settings.setValue("placebo_settings/deband_grain", QString("%1").arg(grain, 0, 'f', 1));
}

bool Settings::GetPlaceboSigmoidEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/sigmoid", "yes").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboSigmoidEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/sigmoid", "yes");
	else
		placebo_settings.setValue("placebo_settings/sigmoid", "no");
}

static const QMap<PlaceboSigmoidPreset, QString> placebo_sigmoid_preset_values = {
	{ PlaceboSigmoidPreset::None, "" },
	{ PlaceboSigmoidPreset::Default, "default" },
};

static const PlaceboSigmoidPreset placebo_sigmoid_preset_default = PlaceboSigmoidPreset::None;

PlaceboSigmoidPreset Settings::GetPlaceboSigmoidPreset() const
{
	auto v = placebo_settings.value("placebo_settings/sigmoid_preset", placebo_sigmoid_preset_values[placebo_sigmoid_preset_default]).toString();
	return placebo_sigmoid_preset_values.key(v, placebo_sigmoid_preset_default);
}

void Settings::SetPlaceboSigmoidPreset(PlaceboSigmoidPreset preset)
{
	if(placebo_sigmoid_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/sigmoid_preset");
	else
		placebo_settings.setValue("placebo_settings/sigmoid_preset", placebo_sigmoid_preset_values[preset]);
}

float Settings::GetPlaceboSigmoidCenter() const
{
	return placebo_settings.value("placebo_settings/sigmoid_center", 0.75).toFloat();
}

void Settings::SetPlaceboSigmoidCenter(float center)
{
	placebo_settings.setValue("placebo_settings/sigmoid_center", QString("%1").arg(center, 0, 'f', 2));
}

float Settings::GetPlaceboSigmoidSlope() const
{
	return placebo_settings.value("placebo_settings/sigmoid_slope", 6.5).toFloat();
}

void Settings::SetPlaceboSigmoidSlope(float slope)
{
	placebo_settings.setValue("placebo_settings/sigmoid_slope", QString("%1").arg(slope, 0, 'f', 1));
}

bool Settings::GetPlaceboColorAdjustmentEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/color_adjustment", "yes").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboColorAdjustmentEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/color_adjustment", "yes");
	else
		placebo_settings.setValue("placebo_settings/color_adjustment", "no");
}

static const QMap<PlaceboColorAdjustmentPreset, QString> placebo_color_adjustment_preset_values = {
	{ PlaceboColorAdjustmentPreset::None, "" },
	{ PlaceboColorAdjustmentPreset::Neutral, "neutral" },
};

static const PlaceboColorAdjustmentPreset placebo_color_adjustment_preset_default = PlaceboColorAdjustmentPreset::None;

PlaceboColorAdjustmentPreset Settings::GetPlaceboColorAdjustmentPreset() const
{
	auto v = placebo_settings.value("placebo_settings/color_adjustment_preset", placebo_color_adjustment_preset_values[placebo_color_adjustment_preset_default]).toString();
	return placebo_color_adjustment_preset_values.key(v, placebo_color_adjustment_preset_default);
}

void Settings::SetPlaceboColorAdjustmentPreset(PlaceboColorAdjustmentPreset preset)
{
	if(placebo_color_adjustment_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/color_adjustment_preset");
	else
		placebo_settings.setValue("placebo_settings/color_adjustment_preset", placebo_color_adjustment_preset_values[preset]);
}

float Settings::GetPlaceboColorAdjustmentBrightness() const
{
	return placebo_settings.value("placebo_settings/brightness", 0.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentBrightness(float brightness)
{
	placebo_settings.setValue("placebo_settings/brightness", QString("%1").arg(brightness, 0, 'f', 2));
}

float Settings::GetPlaceboColorAdjustmentContrast() const
{
	return placebo_settings.value("placebo_settings/contrast", 1.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentContrast(float contrast)
{
	placebo_settings.setValue("placebo_settings/contrast", QString("%1").arg(contrast, 0, 'f', 1));
}

float Settings::GetPlaceboColorAdjustmentSaturation() const
{
	return placebo_settings.value("placebo_settings/saturation", 1.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentSaturation(float saturation)
{
	placebo_settings.setValue("placebo_settings/saturation", QString("%1").arg(saturation, 0, 'f', 2));
}

float Settings::GetPlaceboColorAdjustmentHue() const
{
	return placebo_settings.value("placebo_settings/hue", 0.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentHue(float hue)
{
	placebo_settings.setValue("placebo_settings/hue", QString("%1").arg(hue, 0, 'f', 2));
}

float Settings::GetPlaceboColorAdjustmentGamma() const
{
	return placebo_settings.value("placebo_settings/gamma", 1.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentGamma(float gamma)
{
	placebo_settings.setValue("placebo_settings/gamma", QString("%1").arg(gamma, 0, 'f', 1));
}

float Settings::GetPlaceboColorAdjustmentTemperature() const
{
	return placebo_settings.value("placebo_settings/temperature", 0.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentTemperature(float temperature)
{
	placebo_settings.setValue("placebo_settings/temperature", QString("%1").arg(temperature, 0, 'f', 3));
}

bool Settings::GetPlaceboPeakDetectionEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/peak_detect", "yes").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboPeakDetectionEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/peak_detect", "yes");
	else
		placebo_settings.setValue("placebo_settings/peak_detect", "no");
}

static const QMap<PlaceboPeakDetectionPreset, QString> placebo_peak_detection_preset_values = {
	{ PlaceboPeakDetectionPreset::None, "" },
	{ PlaceboPeakDetectionPreset::Default, "default" },
	{ PlaceboPeakDetectionPreset::HighQuality, "high_quality" },
};

static const PlaceboPeakDetectionPreset placebo_peak_detection_preset_default = PlaceboPeakDetectionPreset::None;

PlaceboPeakDetectionPreset Settings::GetPlaceboPeakDetectionPreset() const
{
	auto v = placebo_settings.value("placebo_settings/peak_detect_preset", placebo_peak_detection_preset_values[placebo_peak_detection_preset_default]).toString();
	return placebo_peak_detection_preset_values.key(v, placebo_peak_detection_preset_default);
}

void Settings::SetPlaceboPeakDetectionPreset(PlaceboPeakDetectionPreset preset)
{
	if(placebo_peak_detection_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/peak_detect_preset");
	else
		placebo_settings.setValue("placebo_settings/peak_detect_preset", placebo_peak_detection_preset_values[preset]);
}

float Settings::GetPlaceboPeakDetectionPeakSmoothingPeriod() const
{
	return placebo_settings.value("placebo_settings/peak_smoothing_period", 20.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionPeakSmoothingPeriod(float period)
{
	placebo_settings.setValue("placebo_settings/peak_smoothing_period", QString("%1").arg(period, 0, 'f', 1));
}

float Settings::GetPlaceboPeakDetectionSceneThresholdLow() const
{
	return placebo_settings.value("placebo_settings/scene_threshold_low", 1.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionSceneThresholdLow(float threshold_low)
{
	placebo_settings.setValue("placebo_settings/scene_threshold_low", QString("%1").arg(threshold_low, 0, 'f', 1));
}

float Settings::GetPlaceboPeakDetectionSceneThresholdHigh() const
{
	return placebo_settings.value("placebo_settings/scene_threshold_high", 3.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionSceneThresholdHigh(float threshold_high)
{
	placebo_settings.setValue("placebo_settings/scene_threshold_high", QString("%1").arg(threshold_high, 0, 'f', 1));
}

float Settings::GetPlaceboPeakDetectionPeakPercentile() const
{
	return placebo_settings.value("placebo_settings/peak_percentile", 100.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionPeakPercentile(float peak)
{
	placebo_settings.setValue("placebo_settings/peak_percentile", QString("%1").arg(peak, 0, 'f', 3));
}

float Settings::GetPlaceboPeakDetectionBlackCutoff() const
{
	return placebo_settings.value("placebo_settings/black_cutoff", 1.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionBlackCutoff(float cutoff)
{
	placebo_settings.setValue("placebo_settings/black_cutoff", QString("%1").arg(cutoff, 0, 'f', 1));
}

bool Settings::GetPlaceboPeakDetectionAllowDelayedPeak() const
{
	bool allowed;
	QString value = placebo_settings.value("placebo_settings/allow_delayed_peak", "no").toString();
	if(value == "yes")
		allowed = true;
	else
		allowed = false;
	return allowed;
}

void Settings::SetPlaceboPeakDetectionAllowDelayedPeak(bool allowed)
{
	if(allowed)
		placebo_settings.setValue("placebo_settings/allow_delayed_peak", "yes");
	else
		placebo_settings.setValue("placebo_settings/allow_delayed_peak", "no");
}

bool Settings::GetPlaceboColorMappingEnabled() const
{
	bool enabled;
	QString value = placebo_settings.value("placebo_settings/color_map", "yes").toString();
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboColorMappingEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/color_map", "yes");
	else
		placebo_settings.setValue("placebo_settings/color_map", "no");
}

static const QMap<PlaceboColorMappingPreset, QString> placebo_color_mapping_preset_values = {
	{ PlaceboColorMappingPreset::None, "" },
	{ PlaceboColorMappingPreset::Default, "default" },
	{ PlaceboColorMappingPreset::HighQuality, "high_quality" },
};

static const PlaceboColorMappingPreset placebo_color_mapping_default = PlaceboColorMappingPreset::None;

PlaceboColorMappingPreset Settings::GetPlaceboColorMappingPreset() const
{
	auto v = placebo_settings.value("placebo_settings/color_map_preset", placebo_color_mapping_preset_values[placebo_color_mapping_default]).toString();
	return placebo_color_mapping_preset_values.key(v, placebo_color_mapping_default);
}

void Settings::SetPlaceboColorMappingPreset(PlaceboColorMappingPreset preset)
{
	if(placebo_color_mapping_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/color_map_preset");
	else
		placebo_settings.setValue("placebo_settings/color_map_preset", placebo_color_mapping_preset_values[preset]);
}

static const QMap<PlaceboGamutMappingFunction, QString> placebo_gamut_mapping_function_values = {
	{ PlaceboGamutMappingFunction::Clip, "clip" },
	{ PlaceboGamutMappingFunction::Perceptual, "perceptual" },
	{ PlaceboGamutMappingFunction::SoftClip, "softclip" },
	{ PlaceboGamutMappingFunction::Relative, "relative" },
	{ PlaceboGamutMappingFunction::Saturation, "saturation" },
	{ PlaceboGamutMappingFunction::Absolute, "absolute" },
	{ PlaceboGamutMappingFunction::Desaturate, "desaturate" },
	{ PlaceboGamutMappingFunction::Darken, "darken" },
	{ PlaceboGamutMappingFunction::Highlight, "highlight" },
	{ PlaceboGamutMappingFunction::Linear, "linear" },
};

static const PlaceboGamutMappingFunction placebo_gamut_mapping_function_default = PlaceboGamutMappingFunction::Perceptual;

PlaceboGamutMappingFunction Settings::GetPlaceboGamutMappingFunction() const
{
	auto v = placebo_settings.value("placebo_settings/gamut_mapping", placebo_gamut_mapping_function_values[placebo_gamut_mapping_function_default]).toString();
	return placebo_gamut_mapping_function_values.key(v, placebo_gamut_mapping_function_default);
}

void Settings::SetPlaceboGamutMappingFunction(PlaceboGamutMappingFunction function)
{
	placebo_settings.setValue("placebo_settings/gamut_mapping", placebo_gamut_mapping_function_values[function]);
}

float Settings::GetPlaceboGamutMappingPerceptualDeadzone() const
{
	return placebo_settings.value("placebo_settings/perceptual_deadzone", 0.30).toFloat();
}

void Settings::SetPlaceboGamutMappingPerceptualDeadzone(float deadzone)
{
	placebo_settings.setValue("placebo_settings/perceptual_deadzone", QString("%1").arg(deadzone, 0, 'f', 2));
}

float Settings::GetPlaceboGamutMappingPerceptualStrength() const
{
	return placebo_settings.value("placebo_settings/perceptual_strength", 0.80).toFloat();
}

void Settings::SetPlaceboGamutMappingPerceptualStrength(float strength)
{
	placebo_settings.setValue("placebo_settings/perceptual_strength", QString("%1").arg(strength, 0, 'f', 2));
}

float Settings::GetPlaceboGamutMappingColorimetricGamma() const
{
	return placebo_settings.value("placebo_settings/colorimetric_gamma", 1.80).toFloat();
}

void Settings::SetPlaceboGamutMappingColorimetricGamma(float gamma)
{
	placebo_settings.setValue("placebo_settings/colorimetric_gamma", QString("%1").arg(gamma, 0, 'f', 2));
}

float Settings::GetPlaceboGamutMappingSoftClipKnee() const
{
	return placebo_settings.value("placebo_settings/softclip_knee", 0.70).toFloat();
}

void Settings::SetPlaceboGamutMappingSoftClipKnee(float knee)
{
	placebo_settings.setValue("placebo_settings/softclip_knee", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboGamutMappingSoftClipDesat() const
{
	return placebo_settings.value("placebo_settings/softclip_desat", 0.35).toFloat();
}

void Settings::SetPlaceboGamutMappingSoftClipDesat(float strength)
{
	placebo_settings.setValue("placebo_settings/softclip_desat", QString("%1").arg(strength, 0, 'f', 2));
}

int Settings::GetPlaceboGamutMappingLut3dSizeI() const
{
	return placebo_settings.value("placebo_settings/lut3d_size_I", 48).toInt();
}

void Settings::SetPlaceboGamutMappingLut3dSizeI(int size)
{
	placebo_settings.setValue("placebo_settings/lut3d_size_I", size);
}

int Settings::GetPlaceboGamutMappingLut3dSizeC() const
{
	return placebo_settings.value("placebo_settings/lut3d_size_C", 32).toInt();
}

void Settings::SetPlaceboGamutMappingLut3dSizeC(int size)
{
	placebo_settings.setValue("placebo_settings/lut3d_size_C", size);
}

int Settings::GetPlaceboGamutMappingLut3dSizeH() const
{
	return placebo_settings.value("placebo_settings/lut3d_size_h", 256).toInt();
}

void Settings::SetPlaceboGamutMappingLut3dSizeH(int size)
{
	placebo_settings.setValue("placebo_settings/lut3d_size_h", size);
}

bool Settings::GetPlaceboGamutMappingLut3dTricubicEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/lut3d_tricubic", "no").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboGamutMappingLut3dTricubicEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/lut3d_tricubic", "yes");
	else
		placebo_settings.setValue("placebo_settings/lut3d_tricubic", "no");
}

bool Settings::GetPlaceboGamutMappingGamutExpansionEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/gamut_expansion", "no").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboGamutMappingGamutExpansionEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/gamut_expansion", "yes");
	else
		placebo_settings.setValue("placebo_settings/gamut_expansion", "no");
}

static const QMap<PlaceboToneMappingFunction, QString> placebo_tone_mapping_function_values = {
	{ PlaceboToneMappingFunction::Clip, "clip" },
	{ PlaceboToneMappingFunction::Spline, "spline" },
	{ PlaceboToneMappingFunction::St209440, "st2094-40" },
	{ PlaceboToneMappingFunction::St209410, "st2094-10" },
	{ PlaceboToneMappingFunction::Bt2390, "bt2390" },
	{ PlaceboToneMappingFunction::Bt2446a, "bt2446a" },
	{ PlaceboToneMappingFunction::Reinhard, "reinhard" },
	{ PlaceboToneMappingFunction::Mobius, "mobius" },
	{ PlaceboToneMappingFunction::Hable, "hable" },
	{ PlaceboToneMappingFunction::Gamma, "gamma" },
	{ PlaceboToneMappingFunction::Linear, "linear" },
	{ PlaceboToneMappingFunction::LinearLight, "linearlight" },
};

static const PlaceboToneMappingFunction placebo_tone_mapping_function_default = PlaceboToneMappingFunction::Spline;

PlaceboToneMappingFunction Settings::GetPlaceboToneMappingFunction() const
{
	auto v = placebo_settings.value("placebo_settings/tone_mapping", placebo_tone_mapping_function_values[placebo_tone_mapping_function_default]).toString();
	return placebo_tone_mapping_function_values.key(v, placebo_tone_mapping_function_default);
}

void Settings::SetPlaceboToneMappingFunction(PlaceboToneMappingFunction function)
{
	placebo_settings.setValue("placebo_settings/tone_mapping", placebo_tone_mapping_function_values[function]);
}

float Settings::GetPlaceboToneMappingKneeAdaptation() const
{
	return placebo_settings.value("placebo_settings/knee_adaptation", 0.4).toFloat();
}

void Settings::SetPlaceboToneMappingKneeAdaptation(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_adaptation", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingKneeMinimum() const
{
	return placebo_settings.value("placebo_settings/knee_minimum", 0.1).toFloat();
}

void Settings::SetPlaceboToneMappingKneeMinimum(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_minimum", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingKneeMaximum() const
{
	return placebo_settings.value("placebo_settings/knee_maximum", 0.8).toFloat();
}

void Settings::SetPlaceboToneMappingKneeMaximum(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_maximum", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingKneeDefault() const
{
	return placebo_settings.value("placebo_settings/knee_default", 0.4).toFloat();
}

void Settings::SetPlaceboToneMappingKneeDefault(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_default", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingKneeOffset() const
{
	return placebo_settings.value("placebo_settings/knee_offset", 1.0).toFloat();
}

void Settings::SetPlaceboToneMappingKneeOffset(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_offset", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingSlopeTuning() const
{
	return placebo_settings.value("placebo_settings/slope_tuning", 1.5).toFloat();
}

void Settings::SetPlaceboToneMappingSlopeTuning(float slope)
{
	placebo_settings.setValue("placebo_settings/slope_tuning", QString("%1").arg(slope, 0, 'f', 1));
}

float Settings::GetPlaceboToneMappingSlopeOffset() const
{
	return placebo_settings.value("placebo_settings/slope_offset", 0.2).toFloat();
}

void Settings::SetPlaceboToneMappingSlopeOffset(float offset)
{
	placebo_settings.setValue("placebo_settings/slope_offset", QString("%1").arg(offset, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingSplineContrast() const
{
	return placebo_settings.value("placebo_settings/spline_contrast", 0.5).toFloat();
}

void Settings::SetPlaceboToneMappingSplineContrast(float contrast)
{
	placebo_settings.setValue("placebo_settings/spline_contrast", QString("%1").arg(contrast, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingReinhardContrast() const
{
	return placebo_settings.value("placebo_settings/reinhard_contrast", 0.5).toFloat();
}

void Settings::SetPlaceboToneMappingReinhardContrast(float contrast)
{
	placebo_settings.setValue("placebo_settings/reinhard_contrast", QString("%1").arg(contrast, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingLinearKnee() const
{
	return placebo_settings.value("placebo_settings/linear_knee", 0.3).toFloat();
}

void Settings::SetPlaceboToneMappingLinearKnee(float knee)
{
	placebo_settings.setValue("placebo_settings/linear_knee", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingExposure() const
{
	return placebo_settings.value("placebo_settings/exposure", 1.0).toFloat();
}

void Settings::SetPlaceboToneMappingExposure(float exposure)
{
	placebo_settings.setValue("placebo_settings/exposure", QString("%1").arg(exposure, 0, 'f', 1));
}

bool Settings::GetPlaceboToneMappingInverseToneMappingEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/inverse_tone_mapping", "no").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboToneMappingInverseToneMappingEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/inverse_tone_mapping", "yes");
	else
		placebo_settings.setValue("placebo_settings/inverse_tone_mapping", "no");
}

static const QMap<PlaceboToneMappingMetadata, QString> placebo_tone_mapping_metadata_values = {
	{ PlaceboToneMappingMetadata::Any, "any" },
	{ PlaceboToneMappingMetadata::None, "none" },
	{ PlaceboToneMappingMetadata::Hdr10, "hdr10" },
	{ PlaceboToneMappingMetadata::Hdr10Plus, "hdr10plus" },
	{ PlaceboToneMappingMetadata::CieY, "cie_y" },
};

static const PlaceboToneMappingMetadata placebo_tone_mapping_metadata_default = PlaceboToneMappingMetadata::Any;

PlaceboToneMappingMetadata Settings::GetPlaceboToneMappingMetadata() const
{
	auto v = placebo_settings.value("placebo_settings/tone_map_metadata", placebo_tone_mapping_metadata_values[placebo_tone_mapping_metadata_default]).toString();
	return placebo_tone_mapping_metadata_values.key(v, placebo_tone_mapping_metadata_default);
}

void Settings::SetPlaceboToneMappingMetadata(PlaceboToneMappingMetadata function)
{
	placebo_settings.setValue("placebo_settings/tone_map_metadata", placebo_tone_mapping_metadata_values[function]);
}

int Settings::GetPlaceboToneMappingToneLutSize() const
{
	return placebo_settings.value("placebo_settings/tone_lut_size", 256).toInt();
}

void Settings::SetPlaceboToneMappingToneLutSize(int size)
{
	placebo_settings.setValue("placebo_settings/tone_lut_size", size);
}

float Settings::GetPlaceboToneMappingContrastRecovery() const
{
	return placebo_settings.value("placebo_settings/contrast_recovery", 0.0).toFloat();
}

void Settings::SetPlaceboToneMappingContrastRecovery(float recovery)
{
	placebo_settings.setValue("placebo_settings/contrast_recovery", QString("%1").arg(recovery, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingContrastSmoothness() const
{
	return placebo_settings.value("placebo_settings/contrast_smoothness", 3.5).toFloat();
}

void Settings::SetPlaceboToneMappingContrastSmoothness(float smoothness)
{
	placebo_settings.setValue("placebo_settings/contrast_smoothness", QString("%1").arg(smoothness, 0, 'f', 1));
}

void Settings::LoadProfiles()
{
	profiles.clear();
	int count = default_settings.beginReadArray("profiles");
	for(int i = 0; i<count; i++)
	{
		default_settings.setArrayIndex(i);
		profiles.append(default_settings.value("settings/profile_name").toString());
	}
	default_settings.endArray();
}

void Settings::SaveProfiles()
{
	default_settings.beginWriteArray("profiles");
	for(int i = 0; i<profiles.size(); i++)
	{
		default_settings.setArrayIndex(i);
		default_settings.setValue("settings/profile_name", profiles[i]);
	}
	default_settings.endArray();
}

void Settings::DeleteProfile(QString profile)
{
	QSettings delete_profile(QSettings::defaultFormat(), QSettings::UserScope, QCoreApplication::organizationName(), QStringLiteral("%1-%2").arg(QCoreApplication::applicationName(), profile));
	registered_hosts.clear();
	manual_hosts.clear();
	controller_mappings.clear();
	SaveRegisteredHosts(&delete_profile);
	SaveHiddenHosts(&delete_profile);
	SaveManualHosts(&delete_profile);
	SaveControllerMappings(&delete_profile);
	delete_profile.remove("settings");
	profiles.removeOne(profile);
	SaveProfiles();
	emit ProfilesUpdated();
	LoadRegisteredHosts();
	LoadHiddenHosts();
	LoadManualHosts();
	LoadControllerMappings();
}

void Settings::LoadRegisteredHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	registered_hosts.clear();
	nickname_registered_hosts.clear();
	ps4s_registered = 0;

	int count = qsettings->beginReadArray("registered_hosts");
	for(int i=0; i<count; i++)
	{
		qsettings->setArrayIndex(i);
		RegisteredHost host = RegisteredHost::LoadFromSettings(qsettings);
		registered_hosts[host.GetServerMAC()] = host;
		nickname_registered_hosts[host.GetServerNickname()] = host;
		if(!chiaki_target_is_ps5(host.GetTarget()))
			ps4s_registered++;
	}
	qsettings->endArray();
	emit RegisteredHostsUpdated();
}

void Settings::SaveRegisteredHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	qsettings->beginWriteArray("registered_hosts");
	int i=0;
	for(const auto &host : registered_hosts)
	{
		qsettings->setArrayIndex(i);
		host.SaveToSettings(qsettings);
		i++;
	}
	qsettings->endArray();
}

void Settings::AddRegisteredHost(const RegisteredHost &host)
{
	registered_hosts[host.GetServerMAC()] = host;
	nickname_registered_hosts[host.GetServerNickname()] = host;
	SaveRegisteredHosts();
	emit RegisteredHostsUpdated();
}

void Settings::RemoveRegisteredHost(const HostMAC &mac)
{
	if(!registered_hosts.contains(mac))
		return;
	registered_hosts.remove(mac);
	SaveRegisteredHosts();
	emit RegisteredHostsUpdated();
}

void Settings::LoadHiddenHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	hidden_hosts.clear();
	int count = qsettings->beginReadArray("hidden_hosts");
	for(int i=0; i<count; i++)
	{
		qsettings->setArrayIndex(i);
		HiddenHost host = HiddenHost::LoadFromSettings(qsettings);
		hidden_hosts[host.GetMAC()] = host;
	}
	qsettings->endArray();
	emit HiddenHostsUpdated();
}

void Settings::SaveHiddenHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	qsettings->beginWriteArray("hidden_hosts");
	int i=0;
	for(const auto &host : hidden_hosts)
	{
		qsettings->setArrayIndex(i);
		host.SaveToSettings(qsettings);
		i++;
	}
	qsettings->endArray();
}

void Settings::AddHiddenHost(const HiddenHost &host)
{
	hidden_hosts[host.GetMAC()] = host;
	SaveHiddenHosts();
	emit HiddenHostsUpdated();
}

void Settings::RemoveHiddenHost(const HostMAC &mac)
{
	if(!hidden_hosts.contains(mac))
		return;
	hidden_hosts.remove(mac);
	SaveHiddenHosts();
	emit HiddenHostsUpdated();
}

void Settings::LoadManualHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	manual_hosts.clear();

	int count = qsettings->beginReadArray("manual_hosts");
	for(int i=0; i<count; i++)
	{
		qsettings->setArrayIndex(i);
		ManualHost host = ManualHost::LoadFromSettings(qsettings);
		if(host.GetID() < 0)
			continue;
		if(manual_hosts_id_next <= host.GetID())
			manual_hosts_id_next = host.GetID() + 1;
		manual_hosts[host.GetID()] = host;
	}
	qsettings->endArray();
	emit ManualHostsUpdated();
}

void Settings::SaveManualHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	qsettings->beginWriteArray("manual_hosts");
	int i=0;
	for(const auto &host : manual_hosts)
	{
		qsettings->setArrayIndex(i);
		host.SaveToSettings(qsettings);
		i++;
	}
	qsettings->endArray();
}

int Settings::SetManualHost(const ManualHost &host)
{
	int id = host.GetID();
	if(id < 0)
		id = manual_hosts_id_next++;
	ManualHost save_host(id, host);
	manual_hosts[id] = std::move(save_host);
	SaveManualHosts();
	emit ManualHostsUpdated();
	return id;
}

void Settings::RemoveManualHost(int id)
{
	manual_hosts.remove(id);
	SaveManualHosts();
	emit ManualHostsUpdated();
}

void Settings::SetControllerMapping(const QString &vidpid, const QString &mapping)
{
	controller_mappings.insert(vidpid, mapping);
	SaveControllerMappings();
	emit ControllerMappingsUpdated();
}

void Settings::RemoveControllerMapping(const QString &vidpid)
{
	controller_mappings.remove(vidpid);
	SaveControllerMappings();
	emit ControllerMappingsUpdated();
}

void Settings::LoadControllerMappings(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	controller_mappings.clear();

	int count = qsettings->beginReadArray("controller_mappings");
	for(int i=0; i<count; i++)
	{
		qsettings->setArrayIndex(i);
		QString vidpid = qsettings->value("vidpid").toString();
		controller_mappings.insert(vidpid, qsettings->value("controller_mapping").toString());
	}
	qsettings->endArray();
	emit ControllerMappingsUpdated();
}

void Settings::SaveControllerMappings(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	qsettings->beginWriteArray("controller_mappings");
	int i=0;
	QMapIterator<QString, QString> j(controller_mappings);
	while (j.hasNext()) {
		qsettings->setArrayIndex(i);
		j.next();
		qsettings->setValue("vidpid", j.key());
		qsettings->setValue("controller_mapping", j.value());
		i++;
	}
	qsettings->endArray();
}

bool Settings::IsValidProfileName(const QString &name)
{
	if(name.isEmpty())
		return true;
	if(name.size() > 120)
		return false;
	if(name == QLatin1String(".") || name == QLatin1String("..") || name.contains(QLatin1String("..")))
		return false;
	if(name.startsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char(' '))
		|| name.startsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char('.')))
		return false;
	for(const QChar ch : name)
	{
		if(ch.unicode() < 0x20u || ch == QLatin1Char('/') || ch == QLatin1Char('\\')
			|| ch == QLatin1Char(':') || ch == QLatin1Char('*') || ch == QLatin1Char('?')
			|| ch == QLatin1Char('"') || ch == QLatin1Char('<') || ch == QLatin1Char('>')
			|| ch == QLatin1Char('|'))
			return false;
	}
	return true;
}

QString Settings::GetChiakiControllerButtonKey(int button)
{
	switch(button)
	{
		case CHIAKI_CONTROLLER_BUTTON_CROSS      : return QStringLiteral("cross");
		case CHIAKI_CONTROLLER_BUTTON_MOON       : return QStringLiteral("moon");
		case CHIAKI_CONTROLLER_BUTTON_BOX        : return QStringLiteral("box");
		case CHIAKI_CONTROLLER_BUTTON_PYRAMID    : return QStringLiteral("pyramid");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT  : return QStringLiteral("d-pad_left");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT : return QStringLiteral("d-pad_right");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_UP    : return QStringLiteral("d-pad_up");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN  : return QStringLiteral("d-pad_down");
		case CHIAKI_CONTROLLER_BUTTON_L1         : return QStringLiteral("l1");
		case CHIAKI_CONTROLLER_BUTTON_R1         : return QStringLiteral("r1");
		case CHIAKI_CONTROLLER_BUTTON_L3         : return QStringLiteral("l3");
		case CHIAKI_CONTROLLER_BUTTON_R3         : return QStringLiteral("r3");
		case CHIAKI_CONTROLLER_BUTTON_OPTIONS    : return QStringLiteral("options");
		case CHIAKI_CONTROLLER_BUTTON_SHARE      : return QStringLiteral("share");
		case CHIAKI_CONTROLLER_BUTTON_TOUCHPAD   : return QStringLiteral("touchpad");
		case CHIAKI_CONTROLLER_BUTTON_PS         : return QStringLiteral("ps");
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_L2  : return QStringLiteral("l2");
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_R2  : return QStringLiteral("r2");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP)    : return QStringLiteral("left_stick_right");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)    : return QStringLiteral("left_stick_up");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP)   : return QStringLiteral("right_stick_right");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP)   : return QStringLiteral("right_stick_up");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN)  : return QStringLiteral("left_stick_left");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN)  : return QStringLiteral("left_stick_down");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN) : return QStringLiteral("right_stick_left");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN) : return QStringLiteral("right_stick_down");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X)       : return QStringLiteral("left_stick_x");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y)       : return QStringLiteral("left_stick_y");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X)      : return QStringLiteral("right_stick_x");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y)      : return QStringLiteral("right_stick_y");
		case static_cast<int>(ControllerButtonExt::MISC1)                     : return QStringLiteral("mic");
		default: return QStringLiteral("unknown");
	}
}

QString Settings::GetChiakiControllerButtonName(int button)
{
	switch(button)
	{
		case CHIAKI_CONTROLLER_BUTTON_CROSS      : return tr("Cross");
		case CHIAKI_CONTROLLER_BUTTON_MOON       : return tr("Moon");
		case CHIAKI_CONTROLLER_BUTTON_BOX        : return tr("Box");
		case CHIAKI_CONTROLLER_BUTTON_PYRAMID    : return tr("Pyramid");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT  : return tr("D-Pad Left");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT : return tr("D-Pad Right");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_UP    : return tr("D-Pad Up");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN  : return tr("D-Pad Down");
		case CHIAKI_CONTROLLER_BUTTON_L1         : return tr("L1");
		case CHIAKI_CONTROLLER_BUTTON_R1         : return tr("R1");
		case CHIAKI_CONTROLLER_BUTTON_L3         : return tr("L3");
		case CHIAKI_CONTROLLER_BUTTON_R3         : return tr("R3");
		case CHIAKI_CONTROLLER_BUTTON_OPTIONS    : return tr("Options");
		case CHIAKI_CONTROLLER_BUTTON_SHARE      : return tr("Share");
		case CHIAKI_CONTROLLER_BUTTON_TOUCHPAD   : return tr("Touchpad");
		case CHIAKI_CONTROLLER_BUTTON_PS         : return tr("PS");
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_L2  : return tr("L2");
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_R2  : return tr("R2");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP)    : return tr("Left Stick Right");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)    : return tr("Left Stick Up");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP)   : return tr("Right Stick Right");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP)   : return tr("Right Stick Up");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN)  : return tr("Left Stick Left");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN)  : return tr("Left Stick Down");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN) : return tr("Right Stick Left");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN) : return tr("Right Stick Down");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X) : return tr("Left Stick X");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y) : return tr("Left Stick Y");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X) : return tr("Right Stick X");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y) : return tr("Right Stick Y");
		case static_cast<int>(ControllerButtonExt::MISC1) : return tr("MIC");
		default: return "Unknown";
	}
}

void Settings::SetControllerButtonMapping(int chiaki_button, Qt::Key key)
{
	auto button_key = GetChiakiControllerButtonKey(chiaki_button);
	settings.setValue("keymap/" + button_key, QKeySequence(key).toString());
	const auto legacy_key = GetChiakiControllerButtonName(chiaki_button).replace(' ', '_').toLower();
	if(legacy_key != button_key && settings.contains("keymap/" + legacy_key))
		settings.remove("keymap/" + legacy_key);
}

QMap<int, Qt::Key> Settings::GetControllerMapping()
{
	// Initialize with default values
	QMap<int, Qt::Key> result =
	{
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , Qt::Key::Key_Return},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , Qt::Key::Key_Backspace},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , Qt::Key::Key_Backslash},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , Qt::Key::Key_C},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , Qt::Key::Key_Left},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, Qt::Key::Key_Right},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , Qt::Key::Key_Up},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , Qt::Key::Key_Down},
		{CHIAKI_CONTROLLER_BUTTON_L1        , Qt::Key::Key_2},
		{CHIAKI_CONTROLLER_BUTTON_R1        , Qt::Key::Key_3},
		{CHIAKI_CONTROLLER_BUTTON_L3        , Qt::Key::Key_5},
		{CHIAKI_CONTROLLER_BUTTON_R3        , Qt::Key::Key_6},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , Qt::Key::Key_O},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , Qt::Key::Key_F},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , Qt::Key::Key_T},
		{CHIAKI_CONTROLLER_BUTTON_PS        , Qt::Key::Key_Escape},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , Qt::Key::Key_1},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , Qt::Key::Key_4},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP)   , Qt::Key::Key_BracketRight},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN) , Qt::Key::Key_BracketLeft},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)   , Qt::Key::Key_Insert},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN) , Qt::Key::Key_Delete},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP)  , Qt::Key::Key_Equal},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN), Qt::Key::Key_Minus},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP)  , Qt::Key::Key_PageUp},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN), Qt::Key::Key_PageDown}
	};

	// Then fill in from settings
	auto chiaki_buttons = result.keys();
	for(auto chiaki_button : chiaki_buttons)
	{
		const auto button_key = GetChiakiControllerButtonKey(chiaki_button);
		if(settings.contains("keymap/" + button_key))
			result[static_cast<int>(chiaki_button)] = QKeySequence(settings.value("keymap/" + button_key).toString())[0].key();
		else
		{
			const auto legacy_key = GetChiakiControllerButtonName(chiaki_button).replace(' ', '_').toLower();
			if(legacy_key != button_key && settings.contains("keymap/" + legacy_key))
				result[static_cast<int>(chiaki_button)] = QKeySequence(settings.value("keymap/" + legacy_key).toString())[0].key();
		}
	}

	return result;
}

void Settings::ClearKeyMapping()
{
	// Initialize with default values
	QMap<int, Qt::Key> result =
	{
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , Qt::Key::Key_Return},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , Qt::Key::Key_Backspace},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , Qt::Key::Key_Backslash},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , Qt::Key::Key_C},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , Qt::Key::Key_Left},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, Qt::Key::Key_Right},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , Qt::Key::Key_Up},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , Qt::Key::Key_Down},
		{CHIAKI_CONTROLLER_BUTTON_L1        , Qt::Key::Key_2},
		{CHIAKI_CONTROLLER_BUTTON_R1        , Qt::Key::Key_3},
		{CHIAKI_CONTROLLER_BUTTON_L3        , Qt::Key::Key_5},
		{CHIAKI_CONTROLLER_BUTTON_R3        , Qt::Key::Key_6},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , Qt::Key::Key_O},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , Qt::Key::Key_F},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , Qt::Key::Key_T},
		{CHIAKI_CONTROLLER_BUTTON_PS        , Qt::Key::Key_Escape},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , Qt::Key::Key_1},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , Qt::Key::Key_4},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP)   , Qt::Key::Key_BracketRight},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN) , Qt::Key::Key_BracketLeft},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)   , Qt::Key::Key_Insert},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN) , Qt::Key::Key_Delete},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP)  , Qt::Key::Key_Equal},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN), Qt::Key::Key_Minus},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP)  , Qt::Key::Key_PageUp},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN), Qt::Key::Key_PageDown}
	};

	// Then fill in from settings
	auto chiaki_buttons = result.keys();
	for(auto chiaki_button : chiaki_buttons)
	{
		const auto button_key = GetChiakiControllerButtonKey(chiaki_button);
		if(settings.contains("keymap/" + button_key))
			settings.remove("keymap/" + button_key);
		const auto legacy_key = GetChiakiControllerButtonName(chiaki_button).replace(' ', '_').toLower();
		if(legacy_key != button_key && settings.contains("keymap/" + legacy_key))
			settings.remove("keymap/" + legacy_key);
	}
}

QMap<Qt::Key, int> Settings::GetControllerMappingForDecoding()
{
	auto map = GetControllerMapping();
	QMap<Qt::Key, int> result;
	for(auto it = map.begin(); it != map.end(); ++it)
	{
		result[it.value()] = it.key();
	}
	return result;
}

#ifdef PS5LINK_BUILD
void Settings::ApplyPxPlayKeyboardPreset()
{
	ClearKeyMapping();
	const QMap<int, Qt::Key> preset = {
		{CHIAKI_CONTROLLER_BUTTON_CROSS, Qt::Key_Return},
		{CHIAKI_CONTROLLER_BUTTON_MOON, Qt::Key_Backspace},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID, Qt::Key_Space},
		{CHIAKI_CONTROLLER_BUTTON_BOX, Qt::Key_C},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, Qt::Key_Right},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT, Qt::Key_Left},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN, Qt::Key_Down},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP, Qt::Key_Up},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP), Qt::Key_D},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN), Qt::Key_A},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN), Qt::Key_S},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP), Qt::Key_W},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP), Qt::Key_L},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN), Qt::Key_J},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN), Qt::Key_K},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP), Qt::Key_I},
		{CHIAKI_CONTROLLER_BUTTON_R1, Qt::Key_E},
		{CHIAKI_CONTROLLER_BUTTON_L1, Qt::Key_Q},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2, Qt::Key_4},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2, Qt::Key_1},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS, Qt::Key_O},
		{CHIAKI_CONTROLLER_BUTTON_SHARE, Qt::Key_F},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD, Qt::Key_T},
		{CHIAKI_CONTROLLER_BUTTON_PS, Qt::Key_Escape},
	};
	for(auto it = preset.constBegin(); it != preset.constEnd(); ++it)
		SetControllerButtonMapping(it.key(), it.value());
}

void Settings::ResetVideoSettings()
{
	const QStringList keys = {
		"settings/rtx_vsr_quality", "settings/dx12_enabled", "settings/dx12_frame_generation",
		"settings/dx12_interpolation",
		"settings/dx12_dlss_sr", "settings/dx12_fsr", "settings/dx12_present_mode",
		"settings/dx12_aspect", "settings/dx12_ambient_style", "settings/dx12_upscale_height",
		"settings/dx12_sharpness", "settings/dx12_error_concealment", "settings/dx12_window_mode",
		"settings/dx12_dither", "settings/dx12_deband", "settings/dx12_sdr_cleanup", "settings/dx12_hdr_passthrough",
		"settings/dx12_hdr_paper_white",
		"settings/dx12_contrast", "settings/dx12_saturation", "settings/dx12_gamma",
		"settings/vsync", "settings/use_zero_copy", "settings/vulkan_deferred_swap"
	};
	for(const QString &key : keys)
		settings.remove(key);
}

void Settings::ResetStreamSettings()
{
	const QStringList keys = {
		"settings/wifi_streaming_mode", "settings/prevent_display_sleep", "settings/performance_mode",
		"settings/controller_polling_ms", "settings/gamepad_quit_hotkey",
		"settings/video_reorder_window_ms", "settings/mute_pc_audio_with_dualsense_headphones",
		"settings/bt_speaker_audio", "settings/start_mic_unmuted",
		"settings/gamepad_idle_enabled", "settings/gamepad_idle_desktop", "settings/gamepad_idle_stream",
		"settings/gamepad_idle_keep_charging",
		"settings/enable_rumble", "settings/enable_adaptive_triggers", "settings/enable_gyro_reset",
		"settings/lightbar_mode", "settings/theme_mode", "settings/volume_controls_system",
		"settings/hide_on_screen_controls", "settings/show_mic_button",
		"settings/show_aspect_button", "settings/show_volume_buttons", "settings/always_request_idr",
		"settings/dx12_touchpad_width", "settings/audio_video_disabled",
		"settings/idr_on_fec_failure", "settings/show_stream_stats"
	};
	for(const QString &key : keys)
		settings.remove(key);
}

QString Settings::GetDataDirectory() const
{
	const QFileInfo info(settings.fileName());
	if(!info.absolutePath().isEmpty())
		return info.absolutePath();
	return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
}

QString Settings::GetControllersDirectory() const
{
	return QDir(GetDataDirectory()).filePath(QStringLiteral("Gamecontroller"));
}

QString Settings::GetShadersDirectory() const
{
	return QDir(GetDataDirectory()).filePath(QStringLiteral("Shaders"));
}
#endif
