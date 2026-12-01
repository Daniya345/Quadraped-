/* ==========================================================
   QUADRUPED INSPECTION ROBOT
   SCRIPT.JS - Virtual Analog Joystick, High-Clearance Gait & RGB
========================================================== */

// TARGET IP ADDRESSES
const ESP32_KINEMATICS_IP = "http://10.22.52.165";  // Main Kinematics ESP32 (Port 80)
const STREAM_URL = "http://10.22.52.188:81/stream";  // ESP32-CAM Stream (Port 81)

/* DOM ELEMENTS */
const currentTime = document.getElementById("currentTime");
const cameraFeed = document.getElementById("cameraFeed");

const speedSlider = document.getElementById("speedSlider");
const speedValue = document.getElementById("speedValue");
const displaySpeed = document.getElementById("displaySpeed");

const directionText = document.getElementById("directionText");
const currentCommand = document.getElementById("currentCommand");
const robotState = document.getElementById("robotState");
const motionState = document.getElementById("motionState");
const terrainState = document.getElementById("terrainState");

const joystickBase = document.getElementById("joystickBase");
const joystickKnob = document.getElementById("joystickKnob");

const btnMudMode = document.getElementById("btnMudMode");
const btnFlatMode = document.getElementById("btnFlatMode");

const btnStart = document.getElementById("btnStart");
const btnWalk = document.getElementById("btnWalk");
const btnStand = document.getElementById("btnStand");
const btnSit = document.getElementById("btnSit");
const btnStop = document.getElementById("btnStop");
const btnReverse = document.getElementById("btnReverse");
const btnEmergency = document.getElementById("btnEmergency");

/* WS2818 LIGHT DOM ELEMENTS */
const btnLightToggle = document.getElementById("btnLightToggle");
const btnLightWhite = document.getElementById("btnLightWhite");
const lightStatusBadge = document.getElementById("lightStatusBadge");
const lightColorPicker = document.getElementById("lightColorPicker");
const lightColorHex = document.getElementById("lightColorHex");
const brightnessSlider = document.getElementById("brightnessSlider");
const brightnessValue = document.getElementById("brightnessValue");

/* STATE VARIABLES */
let robotSpeed = 50;
let lastCommand = "STOP";
let battery = 100;
let isLightOn = true;

let joyDragging = false;
let joyX = 0;
let joyY = 0;
let joySendTimer = null;

/* INITIALIZATION */
window.addEventListener("load", () => {
    console.log("[Dashboard] Initializing Quadruped Analog Control Interface...");
    initializeJoystick();
    initializeKeyboardFallback();
    initializeTerrainToggle();
    initializeButtons();
    initializeSlider();
    initializeLightControls();
    startClock();
    monitorCamera();
    simulateBattery();
    updateWifiStatus(true);
});

/* GENERIC HTTP PARAMETER SENDER */
async function sendControlParam(varName, val) {
    try {
        const response = await fetch(`${ESP32_KINEMATICS_IP}/control?var=${varName}&val=${val}`, {
            method: "GET",
            mode: "cors"
        });
        if (response.ok) {
            updateWifiStatus(true);
        }
    } catch (error) {
        updateWifiStatus(false);
    }
}

async function sendJoystickVector(xPct, yPct) {
    try {
        const response = await fetch(`${ESP32_KINEMATICS_IP}/control?var=joy&x=${xPct}&y=${yPct}`, {
            method: "GET",
            mode: "cors"
        });
        if (response.ok) {
            updateWifiStatus(true);
        }
    } catch (error) {
        updateWifiStatus(false);
    }
}

/* MOTION COMMAND TRANSMISSION */
async function sendCommand(command) {
    lastCommand = command;
    if (currentCommand) currentCommand.textContent = command;
    if (motionState) motionState.textContent = command;
    if (command === "STOP" && directionText) {
        directionText.textContent = "STOP (0%, 0%)";
    }
    await sendControlParam("cmd", command);
}

/* 360° VIRTUAL ANALOG JOYSTICK LOGIC */
function initializeJoystick() {
    if (!joystickBase || !joystickKnob) return;

    const maxRadius = (joystickBase.offsetWidth / 2) - (joystickKnob.offsetWidth / 2);

    function updateKnobPosition(clientX, clientY) {
        const rect = joystickBase.getBoundingClientRect();
        const centerX = rect.left + rect.width / 2;
        const centerY = rect.top + rect.height / 2;

        let dx = clientX - centerX;
        let dy = clientY - centerY;
        const distance = Math.sqrt(dx * dx + dy * dy);

        if (distance > maxRadius) {
            const angle = Math.atan2(dy, dx);
            dx = Math.cos(angle) * maxRadius;
            dy = Math.sin(angle) * maxRadius;
        }

        joystickKnob.style.transform = `translate(calc(-50% + ${dx}px), calc(-50% + ${dy}px))`;

        // Normalize to -100..+100 (invert Y so up = +100 forward)
        joyX = Math.round((dx / maxRadius) * 100);
        joyY = Math.round((-dy / maxRadius) * 100);

        if (directionText) directionText.textContent = `X: ${joyX}% | Y: ${joyY}%`;
        if (currentCommand) currentCommand.textContent = "JOYSTICK";
        if (motionState) motionState.textContent = "JOYSTICK";
        if (robotState) robotState.textContent = "Crawling";
    }

    function resetJoystick() {
        joyDragging = false;
        joyX = 0;
        joyY = 0;
        clearInterval(joySendTimer);
        joySendTimer = null;

        joystickKnob.style.transform = "translate(-50%, -50%)";
        if (directionText) directionText.textContent = "STOP (0%, 0%)";
        if (robotState) robotState.textContent = "Stopped";
        sendJoystickVector(0, 0);
        sendCommand("STOP");
    }

    function startJoyLoop() {
        if (joySendTimer) return;
        sendJoystickVector(joyX, joyY);
        joySendTimer = setInterval(() => {
            sendJoystickVector(joyX, joyY);
        }, 140);
    }

    // Mouse events
    joystickBase.addEventListener("mousedown", (e) => {
        e.preventDefault();
        joyDragging = true;
        updateKnobPosition(e.clientX, e.clientY);
        startJoyLoop();
    });

    window.addEventListener("mousemove", (e) => {
        if (!joyDragging) return;
        updateKnobPosition(e.clientX, e.clientY);
    });

    window.addEventListener("mouseup", () => {
        if (joyDragging) resetJoystick();
    });

    // Touch events
    joystickBase.addEventListener("touchstart", (e) => {
        e.preventDefault();
        joyDragging = true;
        const touch = e.touches[0];
        updateKnobPosition(touch.clientX, touch.clientY);
        startJoyLoop();
    }, { passive: false });

    window.addEventListener("touchmove", (e) => {
        if (!joyDragging) return;
        const touch = e.touches[0];
        updateKnobPosition(touch.clientX, touch.clientY);
    }, { passive: false });

    window.addEventListener("touchend", () => {
        if (joyDragging) resetJoystick();
    });
}

/* KEYBOARD WASD / ARROW SUPPORT USING JOYSTICK VECTORS */
function initializeKeyboardFallback() {
    const keysDown = new Set();

    function syncKeysToJoystick() {
        let kx = 0;
        let ky = 0;
        if (keysDown.has("ArrowUp") || keysDown.has("w") || keysDown.has("W")) ky += 100;
        if (keysDown.has("ArrowDown") || keysDown.has("s") || keysDown.has("S")) ky -= 100;
        if (keysDown.has("ArrowRight") || keysDown.has("d") || keysDown.has("D")) kx += 100;
        if (keysDown.has("ArrowLeft") || keysDown.has("a") || keysDown.has("A")) kx -= 100;

        if (kx === 0 && ky === 0) {
            if (joystickKnob) joystickKnob.style.transform = "translate(-50%, -50%)";
            sendJoystickVector(0, 0);
            sendCommand("STOP");
            if (robotState) robotState.textContent = "Stopped";
        } else {
            const maxRadius = 78;
            const visualX = (kx / 100) * (maxRadius * 0.7);
            const visualY = (-ky / 100) * (maxRadius * 0.7);
            if (joystickKnob) joystickKnob.style.transform = `translate(calc(-50% + ${visualX}px), calc(-50% + ${visualY}px))`;
            if (directionText) directionText.textContent = `X: ${kx}% | Y: ${ky}%`;
            if (currentCommand) currentCommand.textContent = "JOYSTICK";
            if (robotState) robotState.textContent = "Crawling";
            sendJoystickVector(kx, ky);
        }
    }

    const validKeys = ["ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight", "w", "W", "a", "A", "s", "S", "d", "D"];

    document.addEventListener("keydown", (e) => {
        if (validKeys.includes(e.key)) {
            e.preventDefault();
            if (!keysDown.has(e.key)) {
                keysDown.add(e.key);
                syncKeysToJoystick();
            }
        }
    });

    document.addEventListener("keyup", (e) => {
        if (validKeys.includes(e.key)) {
            keysDown.delete(e.key);
            syncKeysToJoystick();
        }
    });
}

/* TERRAIN CLEARANCE TOGGLE */
function initializeTerrainToggle() {
    btnMudMode?.addEventListener("click", () => {
        btnMudMode.classList.add("active");
        btnFlatMode?.classList.remove("active");
        if (terrainState) terrainState.textContent = "Mud (High)";
        sendControlParam("terrain", "MUD");
    });

    btnFlatMode?.addEventListener("click", () => {
        btnFlatMode.classList.add("active");
        btnMudMode?.classList.remove("active");
        if (terrainState) terrainState.textContent = "Flat (Low)";
        sendControlParam("terrain", "FLAT");
    });
}

/* WS2818 RGB LIGHT CONTROLS */
function updateLightBadge(stateOn) {
    isLightOn = stateOn;
    if (lightStatusBadge) {
        lightStatusBadge.textContent = isLightOn ? "ON" : "OFF";
        lightStatusBadge.className = isLightOn ? "light-badge on" : "light-badge off";
    }
    if (btnLightToggle) {
        btnLightToggle.textContent = isLightOn ? "⏻ Turn Off" : "⏻ Turn On";
        btnLightToggle.className = isLightOn ? "light-btn toggle-on" : "light-btn toggle-off";
    }
}

function initializeLightControls() {
    btnLightToggle?.addEventListener("click", () => {
        updateLightBadge(!isLightOn);
        sendControlParam("light_power", isLightOn ? "1" : "0");
    });

    btnLightWhite?.addEventListener("click", () => {
        if (lightColorPicker) lightColorPicker.value = "#ffffff";
        if (lightColorHex) lightColorHex.textContent = "#FFFFFF";
        updateLightBadge(true);
        sendControlParam("light_color", "ffffff");
    });

    lightColorPicker?.addEventListener("input", () => {
        const hex = lightColorPicker.value.toUpperCase();
        if (lightColorHex) lightColorHex.textContent = hex;
        updateLightBadge(true);
        sendControlParam("light_color", hex.replace("#", ""));
    });

    brightnessSlider?.addEventListener("input", () => {
        if (brightnessValue) brightnessValue.textContent = brightnessSlider.value + "%";
    });

    brightnessSlider?.addEventListener("change", () => {
        sendControlParam("light_brightness", brightnessSlider.value);
    });
}

/* ACTION BUTTON CONTROLS */
function initializeButtons() {
    btnStart?.addEventListener("click", () => {
        if (robotState) robotState.textContent = "Running";
        sendCommand("START");
    });

    btnWalk?.addEventListener("click", () => {
        if (robotState) robotState.textContent = "Walking";
        sendCommand("WALK");
    });

    btnReverse?.addEventListener("click", () => {
        if (robotState) robotState.textContent = "Reversing";
        sendCommand("REVERSE");
    });

    btnStand?.addEventListener("click", () => {
        if (robotState) robotState.textContent = "Standing";
        sendCommand("STAND");
    });

    btnSit?.addEventListener("click", () => {
        if (robotState) robotState.textContent = "Sitting";
        sendCommand("SIT");
    });

    btnStop?.addEventListener("click", () => {
        clearInterval(joySendTimer);
        joySendTimer = null;
        if (joystickKnob) joystickKnob.style.transform = "translate(-50%, -50%)";
        if (robotState) robotState.textContent = "Stopped";
        sendCommand("STOP");
    });

    btnEmergency?.addEventListener("click", () => {
        clearInterval(joySendTimer);
        joySendTimer = null;
        if (joystickKnob) joystickKnob.style.transform = "translate(-50%, -50%)";
        if (robotState) robotState.textContent = "EMERGENCY STOP";
        sendCommand("EMERGENCY_STOP");
    });
}

/* WALKING SPEED SLIDER */
function initializeSlider() {
    speedSlider?.addEventListener("input", () => {
        robotSpeed = speedSlider.value;
        if (speedValue) speedValue.textContent = robotSpeed + "%";
        if (displaySpeed) displaySpeed.textContent = robotSpeed + "%";
    });

    speedSlider?.addEventListener("change", () => {
        sendControlParam("speed", speedSlider.value);
    });
}

/* CLOCK & MONITORING */
function startClock() {
    updateClock();
    setInterval(updateClock, 1000);
}

function updateClock() {
    if (currentTime) currentTime.textContent = new Date().toLocaleTimeString();
}

/* CAMERA STREAM MONITORING & AUTO-RECONNECT */
function monitorCamera() {
    if (!cameraFeed) return;
    const cameraStatus = document.getElementById("cameraStatus");
    cameraFeed.src = STREAM_URL;

    cameraFeed.onload = () => {
        if (cameraStatus) cameraStatus.textContent = "Online";
    };

    cameraFeed.onerror = () => {
        if (cameraStatus) cameraStatus.textContent = "Offline";
        setTimeout(() => {
            cameraFeed.src = `${STREAM_URL}?t=${new Date().getTime()}`;
        }, 1500);
    };
}

function simulateBattery() {
    setInterval(() => {
        if (battery > 0) battery--;
        const b = document.getElementById("batteryLevel");
        if (b) b.textContent = battery + "%";
    }, 60000);
}

function updateWifiStatus(connected = true) {
    const wifi = document.getElementById("wifiStatus");
    const wifiState = document.getElementById("wifiState");

    if (connected) {
        if (wifi) { wifi.textContent = "Connected"; wifi.className = "status-value online"; }
        if (wifiState) wifiState.textContent = "Connected";
    } else {
        if (wifi) { wifi.textContent = "Disconnected"; wifi.className = "status-value"; }
        if (wifiState) wifiState.textContent = "Disconnected";
    }
}