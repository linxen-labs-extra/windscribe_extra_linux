# Preserve the app binaries and their RPATHs from the tested build.
%global debug_package %{nil}
%global __os_install_post %{nil}
# These libraries are private to /opt/windscribe and shipped in the payload.
%global __provides_exclude_from ^/opt/windscribe/lib/.*$
%global __requires_exclude ^lib(wsnet[.]so|crypto[.]so[.]4|ssl[.]so[.]4)[(]

Name:           windscribe
Version:        %{app_version}
Release:        %{ikev2_release}
Summary:        Unofficial Windscribe desktop app with IKEv2
License:        GPL-2.0-only
URL:            https://github.com/linxen-labs-extra/windscribe_extra_linux
Source0:        windscribe.tar
ExclusiveArch:  x86_64
Conflicts:      windscribe-cli
Provides:       group(windscribe)

Requires:       ca-certificates
Requires:       coreutils
Requires:       /usr/bin/gpgv
Requires:       /usr/bin/pkexec
Requires:       iproute
Requires:       iputils
Requires:       iw
Requires:       nftables
Requires:       procps-ng
Requires:       psmisc
Requires:       strongswan
Requires(pre):  shadow-utils
Requires(posttrans): systemd
%{?systemd_requires}

%description
An unofficial build of the Windscribe desktop app with IKEv2 and Terminate Sockets.

%install
mkdir -p %{buildroot}
tar -xf %{SOURCE0} -C %{buildroot}
mkdir -p %{buildroot}%{_bindir}
ln -s ../../opt/windscribe/windscribe-cli %{buildroot}%{_bindir}/windscribe-cli
echo linux_rpm_x64 > %{buildroot}%{_sysconfdir}/windscribe/platform

%pre
getent group windscribe >/dev/null || groupadd -r windscribe || exit 1
id -u windscribe >/dev/null 2>&1 || useradd -r -g windscribe -s /sbin/nologin windscribe || exit 1

%post
%systemd_post windscribe-helper.service
if systemctl is-active --quiet NetworkManager.service; then
    nmcli general reload conf || :
fi

%posttrans
systemctl daemon-reload || :
if systemctl is-enabled --quiet windscribe-helper.service; then
    systemctl restart windscribe-helper.service || :
else
    systemctl try-restart windscribe-helper.service || :
fi

%preun
%systemd_preun windscribe-helper.service
if [ "$1" -eq 0 ]; then
    /opt/windscribe/helper --cleanup-ikev2 || :
fi

%postun
%systemd_postun windscribe-helper.service
if [ "$1" -eq 0 ]; then
    if systemctl is-active --quiet NetworkManager.service; then
        nmcli general reload conf || :
    fi
    rm -f /run/charon.windscribe.*
fi

%files
%dir %{_sysconfdir}/windscribe
%dir %{_sysconfdir}/windscribe/autostart
%config(noreplace) %{_sysconfdir}/windscribe/autostart/windscribe.desktop
%{_sysconfdir}/windscribe/platform
%dir /opt/windscribe
%attr(2755,root,windscribe) /opt/windscribe/Windscribe
/opt/windscribe/helper
/opt/windscribe/lib/
/opt/windscribe/open_source_licenses.txt
/opt/windscribe/scripts/
/opt/windscribe/windscribe*
%{_bindir}/windscribe-cli
%{_unitdir}/windscribe-helper.service
%{_presetdir}/69-windscribe-helper.preset
%{_prefix}/lib/NetworkManager/conf.d/90-windscribe.conf
%{_datadir}/applications/windscribe.desktop
%{_datadir}/icons/hicolor/*/apps/Windscribe.png
