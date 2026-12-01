// The connection to the robot: Bluetooth (Nordic UART) or USB serial.

import { closeSheet, log, openSheet, toast } from './ui';

const NUS_SERVICE = '6e400001-b5a3-f393-e0a9-e50e24dcca9e';
const NUS_RX = '6e400002-b5a3-f393-e0a9-e50e24dcca9e';
const NUS_TX = '6e400003-b5a3-f393-e0a9-e50e24dcca9e';

export interface RobotListener {
  /** Connected to, or lost, the robot. `name` is empty when not connected. */
  connection?(connected: boolean, name: string): void;
  /** One Bluetooth message, exactly as received. */
  message?(text: string): void;
  /** Text from USB, in pieces of any size. */
  stream?(text: string): void;
}

const listeners: RobotListener[] = [];
export function onRobot(listener: RobotListener): void {
  listeners.push(listener);
}

/* eslint-disable @typescript-eslint/no-explicit-any -- Web Bluetooth and Web Serial have no built-in types */
let bleDevice: any = null;
let bleRx: any = null;
let port: any = null;
let reader: any = null;

export const connected = (): boolean => !!(bleRx || port);

export const openRobotSheet = openSheet;

/** For actions that need the robot: says so and offers to connect. */
export function needRobot(): boolean {
  if (connected()) return true;
  toast('Connect your robot first');
  openSheet();
  return false;
}

function announce(name: string): void {
  listeners.forEach((l) => l.connection?.(connected(), name));
}

// ---------------------------------------------------------------- sending

async function sendBle(command: string): Promise<boolean> {
  const data = new TextEncoder().encode(command + '\n');
  try {
    if (bleRx.writeValueWithoutResponse) await bleRx.writeValueWithoutResponse(data);
    else if (bleRx.writeValueWithResponse) await bleRx.writeValueWithResponse(data);
    else await bleRx.writeValue(data);
    return true;
  } catch (first: any) {
    log(`Bluetooth: ${first.message}, trying again`);
    try {
      await bleRx.writeValue(data);
      return true;
    } catch (second: any) {
      log(`Bluetooth: could not send (${second.message})`);
      return false;
    }
  }
}

async function sendUsb(command: string): Promise<boolean> {
  try {
    const writer = port.writable.getWriter();
    try {
      await writer.write(new TextEncoder().encode(command + '\n'));
    } finally {
      writer.releaseLock();
    }
    return true;
  } catch (err: any) {
    log(`USB: ${err.message}`);
    return false;
  }
}

export async function send(command: string): Promise<boolean> {
  if (!connected()) return false;
  log(`→ ${command.length > 60 ? command.slice(0, 60) + '…' : command}`);
  return bleRx ? sendBle(command) : sendUsb(command);
}

// ---------------------------------------------------------------- Bluetooth

const NO_BLUETOOTH = 'Bluetooth needs Chrome or Edge, on a secure (https) page.';
const NO_USB = 'USB needs Chrome or Edge on a computer.';

async function connectBle(showAll: boolean): Promise<void> {
  const bluetooth = (navigator as any).bluetooth;
  if (!bluetooth) {
    toast(NO_BLUETOOTH);
    return;
  }
  let device: any;
  try {
    const optionalServices = [NUS_SERVICE];
    device = await bluetooth.requestDevice(showAll
      ? { acceptAllDevices: true, optionalServices }
      : { filters: [{ services: [NUS_SERVICE] }, { namePrefix: 'YUYK' }, { namePrefix: 'Pomm' }], optionalServices });
  } catch (err: any) {
    if (err.name !== 'NotFoundError') toast(`Bluetooth: ${err.message}`);   // NotFoundError: chooser closed
    return;
  }

  try {
    log('Bluetooth: connecting…');
    bleDevice = device;
    device.addEventListener('gattserverdisconnected', () => lostBle(device));
    const server = await device.gatt.connect();
    await new Promise((r) => setTimeout(r, 250));   // Windows needs a moment to find the services
    const service = await server.getPrimaryService(NUS_SERVICE);
    const rx = await service.getCharacteristic(NUS_RX);
    const tx = await service.getCharacteristic(NUS_TX);
    await tx.startNotifications();
    tx.addEventListener('characteristicvaluechanged', (event: any) => {
      const text = new TextDecoder().decode(event.target.value);
      log(`← ${text.trim()}`);
      listeners.forEach((l) => l.message?.(text));
    });
    bleRx = rx;
    await send('PING');
    announce(device.name || 'PommAI');
    closeSheet();
    toast(`Connected to ${device.name || 'PommAI'}`);
  } catch (err: any) {
    log(`Bluetooth: ${err.message}`);
    toast(`Bluetooth: ${err.message}`);
    if (device.gatt.connected) device.gatt.disconnect();
    else lostBle(device);
  }
}

function lostBle(device: any): void {
  if (device !== bleDevice) return;
  const had = !!bleRx;
  bleDevice = null;
  bleRx = null;
  announce('');
  if (had) toast('Bluetooth disconnected');
}

// ---------------------------------------------------------------- USB

async function connectUsb(): Promise<void> {
  const serial = (navigator as any).serial;
  if (!serial) {
    toast(NO_USB);
    return;
  }
  try {
    const chosen = await serial.requestPort();
    await chosen.open({ baudRate: 115200 });
    port = chosen;
    void readUsb(chosen);
    await send('PING');
    announce('USB');
    closeSheet();
    toast('Connected by USB');
  } catch (err: any) {
    if (err.name !== 'NotFoundError') toast(`USB: ${err.message}`);
  }
}

// Passes on what the robot sends, until the port is closed or unplugged.
async function readUsb(mine: any): Promise<void> {
  const decoder = new TextDecoder();
  try {
    reader = mine.readable.getReader();
    for (;;) {
      const { value, done } = await reader.read();
      if (done) break;
      const text = decoder.decode(value, { stream: true });
      listeners.forEach((l) => l.stream?.(text));
    }
    reader.releaseLock();
    await mine.close();
  } catch (err: any) {
    log(`USB: ${err.message}`);
  }
  reader = null;
  if (port === mine) {
    port = null;
    announce('');
    toast('USB disconnected');
  }
}

export function disconnect(): void {
  if (bleDevice?.gatt.connected) bleDevice.gatt.disconnect();
  if (port) {
    port = null;
    reader?.cancel().catch(() => undefined);   // lets readUsb() close the port
    announce('');
  }
  toast('Disconnected');
}

export function initRobot(): void {
  const on = (id: string, f: () => void): void => document.getElementById(id)?.addEventListener('click', f);
  on('connect-ble', () => void connectBle(false));
  on('connect-ble-all', () => void connectBle(true));
  on('connect-usb', () => void connectUsb());
  on('disconnect', disconnect);
  if (!(navigator as any).bluetooth) document.getElementById('ble-note')!.textContent = NO_BLUETOOTH;
  if (!(navigator as any).serial) document.getElementById('usb-note')!.textContent = NO_USB;
}
