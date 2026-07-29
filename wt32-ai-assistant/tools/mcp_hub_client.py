#!/usr/bin/env python3
"""
WT32 MCP Hub 客户端

功能：
  1. 通过 mDNS 发现局域网内的 WT32 MCP Hub
  2. 向 Hub 注册本机的 MCP 工具信息

用法：
  # 扫描发现 Hub（默认等 5 秒）
  python3 mcp_hub_client.py discover

  # 注册 MCP 设备（自动发现 Hub）
  python3 mcp_hub_client.py register my-pc http://192.168.1.10:3000/mcp --tools led.switch screen.brightness

  # 注册时指定 Hub IP（跳过 mDNS 发现）
  python3 mcp_hub_client.py register my-pc http://192.168.1.10:3000/mcp --host 192.168.1.50

  # 查看已注册的设备
  python3 mcp_hub_client.py list

  # 删除设备
  python3 mcp_hub_client.py remove my-pc

依赖：pip install zeroconf
（HTTP 部分用标准库 urllib，无需额外安装）
"""

import json
import sys
import time
import urllib.request
import urllib.error

# ---------- mDNS 发现 ----------

# WT32 Hub 广播的 mDNS 服务类型
HUB_SERVICE_TYPE = "_mcp-hub._tcp.local."
HUB_PORT = 8080


def discover_hub(timeout: int = 5) -> list[dict]:
    """扫描 mDNS，返回找到的 Hub 列表 [{name, ip, port, props}]"""
    from zeroconf import Zeroconf, ServiceBrowser, ServiceListener

    found: list[dict] = []

    class HubListener(ServiceListener):
        """mDNS 服务监听器，发现 _mcp-hub._tcp 服务时记录信息"""
        def add_service(self, zc, type_, name):
            info = zc.get_service_info(type_, name)
            if not info:
                return
            addrs = info.parsed_addresses()
            # 解析 TXT 记录为字符串字典
            props = {}
            for k, v in info.properties.items():
                key = k.decode() if isinstance(k, bytes) else k
                val = v.decode() if isinstance(v, bytes) else v
                props[key] = val
            found.append({
                "name": name,
                "ip": addrs[0] if addrs else "?",
                "port": info.port,
                "props": props,
            })
            print(f"  发现: {name}  ->  {addrs[0] if addrs else '?'}:{info.port}")

        def remove_service(self, zc, type_, name):
            pass

        def update_service(self, zc, type_, name):
            pass

    zc = Zeroconf()
    listener = HubListener()
    browser = ServiceBrowser(zc, HUB_SERVICE_TYPE, listener=listener)

    print(f"正在扫描 mDNS ({timeout}s) ...")
    try:
        time.sleep(timeout)
    except KeyboardInterrupt:
        pass
    finally:
        browser.cancel()
        zc.close()

    return found


def find_hub_ip(timeout: int = 5) -> str | None:
    """发现 Hub 并返回第一个 IP，找不到返回 None"""
    hubs = discover_hub(timeout)
    return hubs[0]["ip"] if hubs else None


# ---------- HTTP 请求（不依赖 requests 库） ----------

def http_post(url: str, data: dict) -> tuple[int, str]:
    """发送 JSON POST，返回 (状态码, 响应体)"""
    body = json.dumps(data).encode()
    req = urllib.request.Request(
        url, data=body,
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=5) as resp:
            return resp.status, resp.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()
    except urllib.error.URLError as e:
        return 0, str(e.reason)


def http_get(url: str) -> tuple[int, str]:
    """发送 GET，返回 (状态码, 响应体)"""
    try:
        with urllib.request.urlopen(url, timeout=5) as resp:
            return resp.status, resp.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()
    except urllib.error.URLError as e:
        return 0, str(e.reason)


def http_delete(url: str) -> tuple[int, str]:
    """发送 DELETE，返回 (状态码, 响应体)"""
    req = urllib.request.Request(url, method="DELETE")
    try:
        with urllib.request.urlopen(req, timeout=5) as resp:
            return resp.status, resp.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()
    except urllib.error.URLError as e:
        return 0, str(e.reason)


# ---------- 业务操作 ----------

def register(base_url: str, name: str, endpoint: str,
             tools: list[str] | None = None, description: str = ""):
    """向 Hub 注册一个 MCP 设备"""
    # 构造请求体，对应 ESP32 端 s_devices 的字段
    payload = {
        "name": name,               # 设备名称（同时作为去重 key）
        "mcp_endpoint": endpoint,   # MCP 服务地址
        "tools": tools or [],       # 工具名列表
        "description": description, # 可选描述
    }
    code, body = http_post(f"{base_url}/api/mcp", payload)
    print(f"注册 {'成功' if code == 200 else '失败'} ({code}): {body}")


def list_devices(base_url: str):
    """查询 Hub 上已注册的所有设备"""
    code, body = http_get(f"{base_url}/api/mcp")
    if code != 200:
        print(f"查询失败 ({code}): {body}")
        return
    data = json.loads(body)
    devices = data.get("devices", [])
    if not devices:
        print("暂无已注册设备")
        return
    print(f"已注册设备 ({len(devices)}):")
    for d in devices:
        tools = ", ".join(d.get("tools", [])) or "无"
        print(f"  {d['name']}  {d['mcp_endpoint']}  工具=[{tools}]  "
              f"描述={d.get('description', '')}")


def remove(base_url: str, name: str):
    """从 Hub 删除指定设备"""
    code, body = http_delete(f"{base_url}/api/mcp?name={name}")
    print(f"删除 {'成功' if code == 200 else '失败'} ({code}): {body}")


def health(base_url: str):
    """Hub 健康检查"""
    code, body = http_get(f"{base_url}/api/health")
    print(f"健康状态: {body}")


# ---------- 命令行入口 ----------

def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "register"

    # ---- discover: 扫描 mDNS 发现 Hub ----
    if cmd == "discover":
        timeout = int(sys.argv[2]) if len(sys.argv) > 2 else 5
        hubs = discover_hub(timeout)
        if not hubs:
            print("未发现 MCP Hub")
        else:
            for h in hubs:
                print(f"  {h['ip']}:{h['port']}  ({h['name']})")

    # ---- register: 注册 MCP 设备 ----
    # 用法: register <设备名> <MCP端点> [--host HubIP] [--tools 工具1 工具2] [--desc 描述]
    elif cmd == "register":
        # # if len(sys.argv) < 4:
        #     print("用法: register <设备名> <MCP端点URL> [--host IP] [--tools t1 t2] [--desc 描述]")
        #     sys.exit(1)

        name = sys.argv[2] if len(sys.argv) > 2 else "LTL"  # 设备名
        endpoint = sys.argv[3] if len(sys.argv) > 3 else "local"  # MCP 端点 URL
        host = None                   # Hub IP（默认自动发现）
        tools: list[str] = []
        desc = ""

        # 解析可选参数
        i = 4
        while i < len(sys.argv):
            if sys.argv[i] == "--host" and i + 1 < len(sys.argv):
                host = sys.argv[i + 1]; i += 2
            elif sys.argv[i] == "--tools":
                i += 1
                while i < len(sys.argv) and not sys.argv[i].startswith("--"):
                    tools.append(sys.argv[i]); i += 1
            elif sys.argv[i] == "--desc" and i + 1 < len(sys.argv):
                desc = sys.argv[i + 1]; i += 2
            else:
                i += 1

        # 如果没指定 host，通过 mDNS 自动发现
        if not host:
            host = find_hub_ip()
            if not host:
                print("未发现 Hub，请用 --host 指定 IP")
                sys.exit(1)

        base_url = f"http://{host}:{HUB_PORT}"
        register(base_url, name, endpoint, tools, desc)

    # ---- list: 查看已注册设备 ----
    elif cmd == "list":
        host = None
        if len(sys.argv) > 2:
            host = sys.argv[2]
        if not host:
            host = find_hub_ip()
            if not host:
                print("未发现 Hub，请指定 IP: list <HubIP>")
                sys.exit(1)
        list_devices(f"http://{host}:{HUB_PORT}")

    # ---- remove: 删除设备 ----
    elif cmd == "remove":
        if len(sys.argv) < 3:
            print("用法: remove <设备名> [HubIP]")
            sys.exit(1)
        dev_name = sys.argv[2]
        host = sys.argv[3] if len(sys.argv) > 3 else None
        if not host:
            host = find_hub_ip()
            if not host:
                print("未发现 Hub，请指定 IP: remove <设备名> <HubIP>")
                sys.exit(1)
        remove(f"http://{host}:{HUB_PORT}", dev_name)

    # ---- health: 健康检查 ----
    elif cmd == "health":
        host = None
        if len(sys.argv) > 2:
            host = sys.argv[2]
        if not host:
            host = find_hub_ip()
            if not host:
                print("未发现 Hub，请指定 IP: health <HubIP>")
                sys.exit(1)
        health(f"http://{host}:{HUB_PORT}")

    else:
        print(f"未知命令: {cmd}")
        print("可用命令: discover, register, list, remove, health")
        sys.exit(1)


if __name__ == "__main__":
    main()
