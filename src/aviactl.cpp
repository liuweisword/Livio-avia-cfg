#include <chrono>
#include <arpa/inet.h>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "livox_sdk.h"

namespace {
std::mutex g_mutex;
std::condition_variable g_cv;
bool g_connected = false;
bool g_finished = false;
uint8_t g_handle = 0;
std::string g_result = "{}";

std::string Escape(const std::string &s) {
  std::string out;
  for (char c : s) { if (c == '"' || c == '\\') out += '\\'; out += c; }
  return out;
}
void Finish(const std::string &json) {
  std::lock_guard<std::mutex> lock(g_mutex); g_result = json; g_finished = true; g_cv.notify_all();
}
void OnCommon(livox_status status, uint8_t, uint8_t response, void *) {
  Finish("{\"ok\":" + std::string(status == kStatusSuccess && response == 0 ? "true" : "false") +
         ",\"status\":" + std::to_string(status) + ",\"response\":" + std::to_string(response) + "}");
}
void OnInfo(livox_status status, uint8_t, DeviceInformationResponse *rsp, void *) {
  if (status != kStatusSuccess || !rsp) { Finish("{\"ok\":false,\"error\":\"设备信息查询失败\"}"); return; }
  Finish("{\"ok\":true,\"firmware\":\"" + std::to_string(rsp->firmware_version[0]) + "." +
         std::to_string(rsp->firmware_version[1]) + "." + std::to_string(rsp->firmware_version[2]) + "." +
         std::to_string(rsp->firmware_version[3]) + "\"}");
}
void OnReturn(livox_status status, uint8_t, LidarGetPointCloudReturnModeResponse *rsp, void *) {
  Finish(status == kStatusSuccess && rsp ? "{\"ok\":true,\"return_mode\":" + std::to_string(rsp->mode) + "}" : "{\"ok\":false,\"error\":\"回波模式读取失败\"}");
}
void OnImu(livox_status status, uint8_t, LidarGetImuPushFrequencyResponse *rsp, void *) {
  Finish(status == kStatusSuccess && rsp ? "{\"ok\":true,\"imu_hz\":" + std::to_string(rsp->freq == kImuFreq200Hz ? 200 : 0) + "}" : "{\"ok\":false,\"error\":\"IMU 频率读取失败\"}");
}
void OnFan(livox_status status, uint8_t, LidarGetFanStateResponse *rsp, void *) {
  Finish(status == kStatusSuccess && rsp ? "{\"ok\":true,\"fan_on\":" + std::string(rsp->state ? "true" : "false") + "}" : "{\"ok\":false,\"error\":\"风扇状态读取失败\"}");
}
void OnExtrinsic(livox_status status, uint8_t, LidarGetExtrinsicParameterResponse *rsp, void *) {
  if (status != kStatusSuccess || !rsp) { Finish("{\"ok\":false,\"error\":\"外参读取失败\"}"); return; }
  Finish("{\"ok\":true,\"roll\":" + std::to_string(rsp->roll) + ",\"pitch\":" + std::to_string(rsp->pitch) +
         ",\"yaw\":" + std::to_string(rsp->yaw) + ",\"x\":" + std::to_string(rsp->x) +
         ",\"y\":" + std::to_string(rsp->y) + ",\"z\":" + std::to_string(rsp->z) + "}");
}
std::string IpString(uint32_t ip) {
  in_addr addr{}; addr.s_addr = ip; char text[INET_ADDRSTRLEN]{};
  return inet_ntop(AF_INET, &addr, text, sizeof(text)) ? text : "";
}
void OnIp(livox_status status, uint8_t, GetDeviceIpModeResponse *rsp, void *) {
  if (status != kStatusSuccess || !rsp || rsp->ret_code != 0) { Finish("{\"ok\":false,\"error\":\"网络配置读取失败\"}"); return; }
  Finish("{\"ok\":true,\"dhcp\":" + std::string(rsp->ip_mode == 0 ? "true" : "false") + ",\"ip\":\"" +
         IpString(rsp->ip_addr) + "\",\"mask\":\"" + IpString(rsp->net_mask) + "\",\"gateway\":\"" + IpString(rsp->gw_addr) + "\"}");
}
bool ParseIp(const std::string &text, uint32_t *out) { in_addr addr{}; if (inet_pton(AF_INET, text.c_str(), &addr) != 1) return false; *out = addr.s_addr; return true; }
void OnParameter(livox_status status, uint8_t, GetDeviceParameterResponse *rsp, void *) {
  if (status != kStatusSuccess || !rsp || rsp->rsp.ret_code != 0) { Finish("{\"ok\":false,\"error\":\"设备参数读取失败\"}"); return; }
  const char *name = rsp->kv.key == kKeyHighSensetivity ? "high_sensitivity" : rsp->kv.key == kKeyScanPattern ? "scan_pattern" : "slot";
  Finish("{\"ok\":true,\"" + std::string(name) + "\":" + std::to_string(rsp->kv.value[0]) + "}");
}
void OnSetParameter(livox_status status, uint8_t, DeviceParameterResponse *rsp, void *) {
  const bool ok = status == kStatusSuccess && rsp && rsp->ret_code == 0;
  Finish("{\"ok\":" + std::string(ok ? "true" : "false") + ",\"status\":" + std::to_string(status) +
         ",\"response\":" + std::to_string(rsp ? rsp->ret_code : 255) + "}");
}
void OnBroadcast(const BroadcastDeviceInfo *info) {
  if (!info || info->dev_type == kDeviceTypeHub || std::string(info->broadcast_code) != "3JEDL82001S0011") return;
  uint8_t handle = 0;
  if (AddLidarToConnect(info->broadcast_code, &handle) == kStatusSuccess) {
    std::lock_guard<std::mutex> lock(g_mutex); g_handle = handle;
  }
}
void OnState(const DeviceInfo *info, DeviceEvent event) {
  if (!info || event != kEventConnect) return;
  std::lock_guard<std::mutex> lock(g_mutex); g_handle = info->handle; g_connected = true; g_cv.notify_all();
}
bool NeedConnected() { std::unique_lock<std::mutex> lock(g_mutex); return g_cv.wait_for(lock, std::chrono::seconds(6), [] { return g_connected; }); }
int IntArg(const std::string &s) { return std::stoi(s); }
float FloatArg(const std::string &s) { return std::stof(s); }

void Execute(const std::vector<std::string> &a) {
  const std::string action = a.empty() ? "" : a[0];
  if (action == "info") QueryDeviceInformation(g_handle, OnInfo, nullptr);
  else if (action == "get-return") LidarGetPointCloudReturnMode(g_handle, OnReturn, nullptr);
  else if (action == "get-imu") LidarGetImuPushFrequency(g_handle, OnImu, nullptr);
  else if (action == "get-fan") LidarGetFanState(g_handle, OnFan, nullptr);
  else if (action == "get-extrinsic") LidarGetExtrinsicParameter(g_handle, OnExtrinsic, nullptr);
  else if (action == "get-high") LidarGetHighSensitivityState(g_handle, OnParameter, nullptr);
  else if (action == "get-scan") LidarGetScanPattern(g_handle, OnParameter, nullptr);
  else if (action == "get-slot") LidarGetSlotNum(g_handle, OnParameter, nullptr);
  else if (action == "get-ip") GetDeviceIpInformation(g_handle, OnIp, nullptr);
  else if (action == "set-return" && a.size() == 2) LidarSetPointCloudReturnMode(g_handle, static_cast<PointCloudReturnMode>(IntArg(a[1])), OnCommon, nullptr);
  else if (action == "set-imu" && a.size() == 2) LidarSetImuPushFrequency(g_handle, IntArg(a[1]) ? kImuFreq200Hz : kImuFreq0Hz, OnCommon, nullptr);
  else if (action == "set-high" && a.size() == 2) (IntArg(a[1]) ? LidarEnableHighSensitivity : LidarDisableHighSensitivity)(g_handle, OnSetParameter, nullptr);
  else if (action == "set-scan" && a.size() == 2) LidarSetScanPattern(g_handle, static_cast<LidarScanPattern>(IntArg(a[1])), OnSetParameter, nullptr);
  else if (action == "set-slot" && a.size() == 2) LidarSetSlotNum(g_handle, static_cast<uint8_t>(IntArg(a[1])), OnSetParameter, nullptr);
  else if (action == "set-fan" && a.size() == 2) (IntArg(a[1]) ? LidarTurnOnFan : LidarTurnOffFan)(g_handle, OnCommon, nullptr);
  else if (action == "sampling" && a.size() == 2) (IntArg(a[1]) ? LidarStartSampling : LidarStopSampling)(g_handle, OnCommon, nullptr);
  else if (action == "set-mode" && a.size() == 2) LidarSetMode(g_handle, static_cast<LidarMode>(IntArg(a[1])), OnCommon, nullptr);
  else if (action == "set-dhcp") SetDynamicIp(g_handle, OnCommon, nullptr);
  else if (action == "set-ip" && a.size() == 4) {
    SetStaticDeviceIpModeRequest req{};
    if (!ParseIp(a[1], &req.ip_addr) || !ParseIp(a[2], &req.net_mask) || !ParseIp(a[3], &req.gw_addr)) { Finish("{\"ok\":false,\"error\":\"IPv4 地址格式无效\"}"); return; }
    SetStaticIp(g_handle, &req, OnCommon, nullptr);
  }
  else if (action == "set-extrinsic" && a.size() == 7) {
    LidarSetExtrinsicParameterRequest req{FloatArg(a[1]), FloatArg(a[2]), FloatArg(a[3]), IntArg(a[4]), IntArg(a[5]), IntArg(a[6])};
    LidarSetExtrinsicParameter(g_handle, &req, OnCommon, nullptr);
  } else Finish("{\"ok\":false,\"error\":\"无效操作或参数\"}");
}
}  // namespace

int main(int argc, char **argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
  if (args.empty()) { std::cout << "{\"ok\":false,\"error\":\"缺少 action\"}\n"; return 2; }
  if (!Init()) { std::cout << "{\"ok\":false,\"error\":\"SDK 初始化失败：可能是 UDP 55000 已被 LidarView/其他控制程序占用\"}\n"; return 1; }
  SetBroadcastCallback(OnBroadcast); SetDeviceStateUpdateCallback(OnState);
  if (!Start() || !NeedConnected()) { std::cout << "{\"ok\":false,\"error\":\"未连接到 Avia；请确认 192.168.1.101 在线，且 UDP 55000 未被其他程序占用\"}\n"; Uninit(); return 1; }
  Execute(args);
  std::unique_lock<std::mutex> lock(g_mutex);
  if (!g_cv.wait_for(lock, std::chrono::seconds(5), [] { return g_finished; })) g_result = "{\"ok\":false,\"error\":\"命令超时\"}";
  std::cout << g_result << std::endl;
  lock.unlock(); Uninit(); return 0;
}
