// ==============================
// Utility-Funktionen
// ==============================

function trim(istring, adddelimiter) {
    while (istring.length > 0 && adddelimiter.indexOf(istring[0]) >= 0) {
        istring = istring.substr(1);
    }
    while (istring.length > 0 && adddelimiter.indexOf(istring[istring.length - 1]) >= 0) {
        istring = istring.substr(0, istring.length - 1);
    }
    return istring;
}

function findDelimiterPos(input, delimiter) {
    let pos = -1;
    for (const akt_del of delimiter) {
        const zw = input.indexOf(akt_del);
        if (zw > -1 && (pos === -1 || zw < pos)) pos = zw;
    }
    return pos;
}

function ZerlegeZeile(input, delimiter = " =\t\r") {
    const Output = [];
    if (input.includes("password") || input.includes("Token")) {
        const pos = input.indexOf("=");
        Output.push(trim(input.substr(0, pos), " \t\r"));
        Output.push(trim(input.substr(pos + 1), " \t\r"));
    } else {
        input = trim(input, delimiter);
        let pos = findDelimiterPos(input, delimiter);
        while (pos > -1) {
            const token = trim(input.substr(0, pos), delimiter);
            Output.push(token);
            input = trim(input.substr(pos + 1), delimiter);
            pos = findDelimiterPos(input, delimiter);
        }
        Output.push(input);
    }
    return Output;
}

function dataURLtoBlob(dataurl) {
    const arr = dataurl.split(',');
    const mime = arr[0].match(/:(.*?);/)[1];
    const bstr = atob(arr[1]);
    const u8arr = new Uint8Array(bstr.length);
    for (let i = 0; i < bstr.length; i++) u8arr[i] = bstr.charCodeAt(i);
    return new Blob([u8arr], { type: mime });
}

// ==============================
// Core-File-Funktionen (async)
// ==============================

async function FileSendContent(_content, _filename, _domainname = "") {
    const upload_path = _domainname + "/upload" + _filename;
    try {
        const res = await fetch(upload_path, { method: "POST", body: _content });
        if (!res.ok) throw new Error(res.statusText);
        return true;
    } catch (err) {
        firework.launch('An error occured: ' + err.message, 'danger', 30000);
        return false;
    }
}

async function FileDeleteOnServer(_filename, _domainname = "") {
    const url = _domainname + "/delete" + _filename;
    try {
        const res = await fetch(url, { method: "POST" });
        if (!res.ok) throw new Error(res.statusText);
        return true;
    } catch (err) {
        firework.launch('Delete failed: ' + err.message, 'danger', 30000);
        return false;
    }
}

async function FileCopyOnServer(_source, _target, _domainname = "") {
    const url = `${_domainname}/editflow?task=copy&in=${_source}&out=${_target}`;
    try {
        const res = await fetch(url);
        if (!res.ok) throw new Error(res.statusText);
        return true;
    } catch (err) {
        firework.launch('Copy failed: ' + err.message, 'danger', 30000);
        return false;
    }
}

async function getNUMBERSList(_domainname) {
    _domainname = _domainname || getDomainname();
    try {
        const res = await fetch(`${_domainname}/editflow?task=namenumbers`);
        if (!res.ok) throw new Error(res.statusText);
        let text = await res.text();
        return text.split("\t").filter(item => item !== "");
    } catch (err) {
        console.warn("getNUMBERSList failed:", err);
        return [];
    }
}

async function getDATAList(_domainname) {
    _domainname = _domainname || getDomainname();
    try {
        const res = await fetch(`${_domainname}/editflow?task=data`);
        if (!res.ok) throw new Error(res.statusText);
        let text = await res.text();
        let list = text.split("\t").filter(item => item !== "");
        list.sort();
        return list;
    } catch (err) {
        console.warn("getDATAList failed:", err);
        return [];
    }
}

async function getTFLITEList(_domainname) {
    _domainname = _domainname || getDomainname();
    try {
        const res = await fetch(`${_domainname}/editflow?task=tflite`);
        if (!res.ok) throw new Error(res.statusText);
        let text = await res.text();
        let list = text.split("\t").filter(item => item !== "");
        list.sort();
        return list;
    } catch (err) {
        console.warn("getTFLITEList failed:", err);
        return [];
    }
}

// ==============================
// Image / Alignment Functions
// ==============================

async function MakeRefImageZW(zw, _enhance, _domainname) {
    let _filename = zw.name.replace("/config/", "/img_tmp/");
    let url = `${_domainname}/editflow?task=cutref&in=/config/reference.jpg&out=${_filename}&x=${zw.x}&y=${zw.y}&dx=${zw.dx}&dy=${zw.dy}`;
    if (_enhance) url += "&enhance=true";

    try {
        const res = await fetch(url);
        const text = await res.text();
        if (text === "CutImage Done") {
            firework.launch(_enhance ? 'Image Contrast got enhanced' : 'Alignment Marker have been updated', 'success', 5000);
            return true;
        } else {
            return false;
        }
    } catch (err) {
        console.warn(err);
        return false;
    }
}

// ==============================
// Config Handling
// ==============================

async function SaveConfigToServer(_domainname) {
    // leere Zeilen am Ende löschen
    while (config_split[config_split.length - 1] === "") config_split.pop();

    const config_gesamt_str = config_split.join("\n");

    await FileDeleteOnServer("/config/config.ini", _domainname);
    return await FileSendContent(config_gesamt_str, "/config/config.ini", _domainname);
}

async function UpdateConfig(zw, _index, _enhance, _domainname) {
    await FileCopyOnServer("/img_tmp/ref_zw.jpg", zw.name, _domainname);
    const name_org = zw.name.replace(".jpg", "_org.jpg");
    await FileCopyOnServer("/img_tmp/ref_zw_org.jpg", name_org, _domainname);
}

// ==============================
// Reader Utility
// ==============================

function createReader(file) {
    return new Promise((resolve, reject) => {
        const reader = new FileReader();
        reader.onload = function(evt) {
            const image = new Image();
            image.onload = function() {
                resolve({ image, width: image.width, height: image.height });
            };
            image.src = evt.target.result;
        };
        reader.onerror = reject;
        reader.readAsDataURL(file);
    });
}