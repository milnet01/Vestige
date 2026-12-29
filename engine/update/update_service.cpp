// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_service.cpp
#include "update/update_service.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace Vestige::Update
{

namespace
{

bool isHttps(const std::string& url)
{
    return url.rfind("https://", 0) == 0;
}

}  // namespace

std::string changelogUrl(const std::string& tag)
{
    return "https://raw.githubusercontent.com/milnet01/Vestige/" + tag + "/CHANGELOG.md";
}

UpdateService::UpdateService(IHttpTransport& transport, Version installed, InstallKind kind,
                             PublicKey key)
    : m_transport(transport), m_installed(std::move(installed)), m_kind(kind), m_key(key)
{
}

CheckResult UpdateService::check(const std::string& skippedVersion, bool manual,
                                 const ProgressFn& progress)
{
    CheckResult result;
    const HttpResult latest = m_transport.get(kReleasesLatestUrl, kMaxApiBytes, progress);
    if (!latest.ok())
    {
        result.error = latest.error.empty()
            ? "GitHub answered with status " + std::to_string(latest.status)
            : latest.error;
        return result;
    }
    auto release = parseLatest(latest.body);
    if (!release)
    {
        result.error = "GitHub's answer could not be read";
        return result;
    }
    result.release = *release;
    if (!isNewer(release->version, m_installed))
    {
        result.status = CheckResult::Status::UpToDate;
        return result;
    }
    result.skipped = !skippedVersion.empty() && toString(release->version) == skippedVersion;
    if (result.skipped && !manual)
    {
        result.status = CheckResult::Status::UpToDate;
        return result;
    }

    if (m_kind == InstallKind::AppImage || m_kind == InstallKind::WindowsZip)
    {
        result.asset = selectAsset(*release, m_kind);
        if (!result.asset)
        {
            result.status = CheckResult::Status::UpToDate;  // nothing installable
            return result;
        }
    }
    result.status = CheckResult::Status::Available;

    const HttpResult oldLog = m_transport.get(changelogUrl("v" + toString(m_installed)),
                                              kMaxChangelogBytes, progress);
    const HttpResult newLog = m_transport.get(changelogUrl(release->tag), kMaxChangelogBytes,
                                              progress);
    if (oldLog.ok() && newLog.ok())
    {
        result.notes = notesSince(oldLog.body, newLog.body);
        result.notesLoaded = true;
    }
    return result;
}

DownloadResult UpdateService::download(const CheckResult& offer, const ProgressFn& progress)
{
    DownloadResult result;
    if (offer.status != CheckResult::Status::Available || !offer.asset)
    {
        result.error = "there is no download for this kind of install";
        return result;
    }
    const SelectedAsset& chosen = *offer.asset;
    if (!isHttps(chosen.asset.url) || !isHttps(chosen.signature.url))
    {
        result.error = "refused a non-https download";
        return result;
    }

    // Cancel works here too, but the sizes are the signature's, not the update's.
    const ProgressFn cancelOnly = [&progress](std::size_t, std::size_t)
    { return !progress || progress(0, 0); };
    const HttpResult sig = m_transport.get(chosen.signature.url, 1024, cancelOnly);
    if (sig.error == CANCELLED_ERROR)
    {
        result.error = sig.error;
        return result;
    }
    if (!sig.ok())
    {
        // A completed transfer with a bad status has no error text: name the
        // status, as the asset download below does.
        result.error = "the signature could not be downloaded: "
            + (sig.error.empty() ? "status " + std::to_string(sig.status) : sig.error);
        return result;
    }
    if (sig.body.size() != Signature{}.size())
    {
        result.error = "the signature file is malformed";
        return result;
    }
    Signature signature{};
    std::copy(sig.body.begin(), sig.body.end(), signature.begin());

    HttpResult file = m_transport.get(chosen.asset.url, kMaxAssetBytes, progress);
    if (!file.ok())
    {
        result.error = file.error.empty()
            ? "the download failed with status " + std::to_string(file.status)
            : file.error;
        return result;
    }
    const auto* data = reinterpret_cast<const std::uint8_t*>(file.body.data());
    if (!verifyDownload(toString(offer.release.version), chosen.asset.name, data,
                        file.body.size(), signature, m_key))
    {
        result.error = "the download could not be verified, so it was not installed";
        return result;
    }
    result.bytes = std::move(file.body);  // up to kMaxAssetBytes: never held twice
    return result;
}

}  // namespace Vestige::Update
