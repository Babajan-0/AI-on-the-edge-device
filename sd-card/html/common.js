/* The UI can also be run locally, but you have to set the IP of your device accordingly.
 * And you also might have to disable CORS in your webbrowser!
 * Eg using https://chromewebstore.google.com/detail/allow-cors-access-control/lhobafahddgcelffkeicbaginigeejlf?utm_source=ext_app_menu on chrome
 * Keep empty to disable using it. Enabling it will break access through a forwared port, see 
 * https://github.com/jomjol/AI-on-the-edge-device/issues/2681 */

var fwVersion = "";
var webUiVersion = "";

//var domainname_for_testing = "";
var domainname_for_testing = "192.168.178.13";

var domainnameCache = "";

/**
 * Returns the domainname with prepended protocol.
 * Example: "http://192.168.178.13" or "http://watermeter.fritz.box"
 */
async function getDomainname() {
    if (domainnameCache !== "") return domainnameCache;

    let host = window.location.hostname;
    let proto = window.location.protocol;

    if (domainname_for_testing !== "") {
        console.log(`Using pre-defined domainname for testing: ${domainname_for_testing}`);

        if (proto === "file:" || proto === "https:") {
            proto = "http:";
        }

        domainnameCache = `${proto}//${domainname_for_testing}`;
    } else {
        domainnameCache = `${proto}//${host}`;
        if (window.location.port !== "") {
            domainnameCache += `:${window.location.port}`;
        }
    }

    return domainnameCache;
}

function UpdatePage(_dosession = true){
    let baseUrl = location.href.split("?")[0];

    if (_dosession) {
        window.location = baseUrl + '?session=' + Math.floor((Math.random() * 1000000) + 1); 
    } else {
        window.location = baseUrl; 
    }
}

async function LoadHostname() {
    try {
        const domain = await getDomainname();
        const response = await fetch(domain + '/info?type=Hostname');

        if (response.ok) {
            const hostname = await response.text();
            document.title = hostname + " - AI on the edge";

            const titleElement = document.getElementById("id_title");
            if (titleElement) {
                titleElement.innerHTML = "Digitizer - AI on the edge - " + hostname;
            }
        } else {
            console.warn("LoadHostname failed:", response.statusText);
        }
    } catch (error) {
        console.warn("LoadHostname error:", error);
    }
}

async function LoadFwVersion() {
    try {
        const domain = await getDomainname();
        const response = await fetch(domain + '/info?type=FirmwareVersion');

        if (response.ok) {
            fwVersion = await response.text();

            const versionElement = document.getElementById("Version");
            if (versionElement) {
                versionElement.innerHTML = fwVersion;
            }

            console.log(fwVersion);
            compareVersions();
        } else {
            fwVersion = "NaN";
        }
    } catch (error) {
        fwVersion = "NaN";
    }
}

async function LoadWebUiVersion() {
    try {
        const domain = await getDomainname();
        const response = await fetch(domain + '/info?type=HTMLVersion');

        if (response.ok) {
            webUiVersion = await response.text();
            console.log("Web UI Version: " + webUiVersion);
            compareVersions();
        } else {
            webUiVersion = "NaN";
        }
    } catch (error) {
        webUiVersion = "NaN";
    }
}

function compareVersions() {
    if (fwVersion === "" || webUiVersion === "") {
        return;
    }

    let fwParts = fwVersion.split(" ");
    let webParts = webUiVersion.split(" ");

    let fWGitHash = fwParts[fwParts.length - 1].substring(0, 7);
    let webUiHash = webParts[webParts.length - 1].substring(0, 7);

    console.log("FW Hash: " + fWGitHash + ", Web UI Hash: " + webUiHash);
    
    if (fWGitHash !== webUiHash) {
        firework.launch(
            "The version of the web interface (" + webUiHash + 
            ") does not match the firmware version (" + 
            fWGitHash + ")! It is suggested to keep them on the same version!",
            'warning',
            30000
        );
    }
}