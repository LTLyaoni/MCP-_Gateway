#!/usr/bin/env python3
"""
MCP 设备模拟器 + Hub 测试客户端

用途：
  1. 模拟一个远程 MCP 设备，启动 HTTP 服务接收 WT32 转发来的工具调用
     (POST <endpoint> body: {"tool":"...","params":{...}})
  2. 通过 mDNS 发现 WT32 Hub 并注册本设备
  3. 提供查询/删除/健康检查等管理命令

模拟的工具：
  - qq.switch        : 模拟qq开关，返回当前状态
  - screen.brightness : 模拟屏幕亮度，返回设置后的值
  - status.query      : 查询设备模拟状态
  - echo              : 原样回显参数（用于调试）

用法示例：
  # 直接运行(默认serve，自动发现Hub注册，名称mcp-sim，端口3000)
  python3 mcp_device_sim.py

  # 指定名称/端口
  python3 mcp_device_sim.py serve --name my-pc --port 3000

  # 指定Hub IP（跳过mDNS发现）
  python3 mcp_device_sim.py serve --name my-pc --port 3000 --hub 192.168.1.50

  # 注册已存在的设备（不启动服务）
  python3 mcp_device_sim.py register my-pc http://192.168.1.10:3000/mcp --hub 192.168.1.50

  # 查询Hub上已注册的设备
  python3 mcp_device_sim.py list --hub 192.168.1.50

  # 删除设备
  python3 mcp_device_sim.py remove my-pc --hub 192.168.1.50

  # 健康检查
  python3 mcp_device_sim.py health --hub 192.168.1.50

  # 发现Hub
  python3 mcp_device_sim.py discover

依赖：pip install zeroconf
"""

import json
import sys
import time
import threading
import urllib.request
import urllib.error
from http.server import BaseHTTPRequestHandler, HTTPServer

# ---------- 配置 ----------

HUB_SERVICE_TYPE = "_mcp-hub._tcp.local."
HUB_PORT = 8080

# 模拟设备状态（线程安全：serve模式下多线程访问）
device_state = {
    "qq": False,
    "brightness": 50,
    "call_count": 0,
}
state_lock = threading.Lock()


# ---------- mDNS 发现 ----------

def discover_hub(timeout: int = 5) -> list[dict]:
    """扫描 mDNS，返回 Hub 列表 [{name, ip, port, props}]"""
    from zeroconf import Zeroconf, ServiceBrowser, ServiceListener

    found: list[dict] = []

    class HubListener(ServiceListener):
        def add_service(self, zc, type_, name):
            info = zc.get_service_info(type_, name)
            if not info:
                return
            addrs = info.parsed_addresses()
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
    hubs = discover_hub(timeout)
    return hubs[0]["ip"] if hubs else None


# ---------- HTTP 工具 ----------

def http_request(method: str, url: str, data: dict | None = None) -> tuple[int, str]:
    """通用HTTP请求，返回(状态码, 响应体)"""
    try:
        body = json.dumps(data).encode() if data else None
        req = urllib.request.Request(
            url, data=body,
            headers={"Content-Type": "application/json"} if body else {},
            method=method,
        )
        with urllib.request.urlopen(req, timeout=5) as resp:
            return resp.status, resp.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()
    except urllib.error.URLError as e:
        return 0, str(e.reason)


# ---------- 模拟设备 HTTP 服务 ----------

class McpDeviceHandler(BaseHTTPRequestHandler):
    """模拟远程MCP设备的HTTP请求处理器"""

    def _send_json(self, code: int, data: dict):
        body = json.dumps(data).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        """处理WT32转发来的MCP工具调用
        Body: {"tool":"<name>","params":{...}}
        Response: {"status":"ok","result":<value>} 或 {"status":"error","message":"..."}
        """
        length = int(self.headers.get("Content-Length", 0))
        try:
            body = json.loads(self.rfile.read(length).decode()) if length else {}
        except json.JSONDecodeError:
            self._send_json(400, {"status": "error", "message": "invalid JSON"})
            return

        tool = body.get("tool", "")
        params = body.get("params", {})

        print(f"\n[收到调用] tool={tool} params={json.dumps(params, ensure_ascii=False)}")

        with state_lock:
            device_state["call_count"] += 1
            count = device_state["call_count"]

        result = self._handle_tool(tool, params)

        if result is None:
            print(f"  -> 未知工具: {tool}")
            self._send_json(404, {
                "status": "error",
                "message": f"tool '{tool}' not found",
            })
        else:
            print(f"  -> 返回: {result}")
            self._send_json(200, {
                "status": "ok",
                "result": result,
                "call_count": count,
            })

    def _handle_tool(self, tool: str, params: dict):
        """模拟工具执行，返回结果值(返回None表示工具不存在)"""
        with state_lock:
            if tool == "qq.switch":
                enable = params.get("enable", False)
                device_state["qq"] = bool(enable)
                return {"success": True, "qq_enabled": device_state["qq"], "message": f"qq已{'开启' if device_state['qq'] else '关闭'}"}

            elif tool == "screen.brightness":
                val = params.get("brightness", 50)
                val = max(0, min(100, int(val)))
                device_state["brightness"] = val
                return {"success": True, "brightness": val, "message": f"亮度已设置为{val}"}

            elif tool == "status.query":
                return {
                    "success": True,
                    "qq_enabled": device_state["qq"],
                    "brightness": device_state["brightness"],
                    "uptime_calls": device_state["call_count"],
                }

            elif tool == "echo":
                return {"success": True, "echo": params}

            return None

    def do_GET(self):
        """健康检查端点"""
        if self.path == "/health":
            with state_lock:
                self._send_json(200, {
                    "status": "ok",
                    "device": "mcp-device-sim",
                    "state": dict(device_state),
                })
        else:
            self._send_json(404, {"status": "error", "message": "not found"})

    def log_message(self, fmt, *args):
        """静默默认日志（自定义打印已在do_POST中处理）"""
        pass


def serve_device(name: str, port: int, hub_ip: str | None):
    """启动模拟MCP设备HTTP服务并注册到Hub"""
    server = HTTPServer(("0.0.0.0", port), McpDeviceHandler)
    print(f"[模拟设备] '{name}' 监听端口 {port}")
    print(f"[模拟设备] 暴露工具: qq.switch, screen.brightness, status.query, echo")
    print(f"[模拟设备] 等待WT32转发调用 (Ctrl+C 退出)\n")

    # 自动发现或使用指定Hub IP
    if not hub_ip:
        print("[注册] 正在发现Hub...")
        hub_ip = find_hub_ip()
        if not hub_ip:
            print("[注册] ✗ 未发现Hub，请用 --hub 指定IP")
            sys.exit(1)

    # 构造本机endpoint（用Hub能访问到的IP）
    # 简单起见：取Hub看到的源IP需要STUN，这里用hostname或手动指定
    # 测试场景下假设设备与Hub同网段，用本机IP即可
    import socket
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect((hub_ip, 80))
        local_ip = s.getsockname()[0]
    except Exception:
        local_ip = "127.0.0.1"
    finally:
        s.close()

    endpoint = f"http://{local_ip}:{port}/mcp"
    print(f"[注册] 本机endpoint: {endpoint}")

    # 注册到Hub — tools用详细格式，包含参数描述让AI模块知道怎么调用
    base_url = f"http://{hub_ip}:{HUB_PORT}"
    code, body = http_request("POST", f"{base_url}/api/mcp", {
        "name": name,
        "mcp_endpoint": endpoint,
        "tools": [
            {"name": "qq.switch",  "params": "{enable:bool}"},
            {"name": "screen.brightness", "params": "{brightness:num 0-100}"},
            {"name": "status.query", "params": "{}"},
            {"name": "echo", "params": "{text:str}"},
        ],
        "description": "Python MCP device simulator",
    })
    if code == 200:
        print(f"[注册] ✓ 注册成功: {body}")
        print(f"[注册] Hub应已触发工具重注册，AI模块现在能看到 remote.call")
        print(f"[注册] 请对AI模块说: '打开my-pc的qq' 或 '查询my-pc状态'")
    else:
        print(f"[注册] ✗ 注册失败 ({code}): {body}")

    # 启动HTTP服务（阻塞）
    print(f"\n[服务] 监听中...")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n[退出] 正在取消注册...")
        http_request("DELETE", f"{base_url}/api/mcp?name={name}")
        print("[退出] 已从Hub删除设备")
        server.shutdown()


# ---------- 管理命令 ----------

def cmd_register(args):
    """register <name> <endpoint> [--hub IP] [--tools t1 t2 ...] [--desc 描述]"""
    if len(args) < 2:
        print("用法: register <name> <endpoint> [--hub IP] [--tools t1 t2 ...] [--desc 描述]")
        sys.exit(1)

    name = args[0]
    endpoint = args[1]
    hub_ip = None
    tools: list[str] = []
    desc = ""

    i = 2
    while i < len(args):
        if args[i] == "--hub" and i + 1 < len(args):
            hub_ip = args[i + 1]; i += 2
        elif args[i] == "--tools":
            i += 1
            while i < len(args) and not args[i].startswith("--"):
                tools.append(args[i]); i += 1
        elif args[i] == "--desc" and i + 1 < len(args):
            desc = args[i + 1]; i += 2
        else:
            i += 1

    if not hub_ip:
        hub_ip = find_hub_ip()
        if not hub_ip:
            print("未发现Hub，请用 --hub 指定IP")
            sys.exit(1)

    base_url = f"http://{hub_ip}:{HUB_PORT}"
    code, body = http_request("POST", f"{base_url}/api/mcp", {
        "name": name,
        "mcp_endpoint": endpoint,
        "tools": tools,
        "description": desc,
    })
    print(f"注册 {'成功' if code == 200 else '失败'} ({code}): {body}")


def cmd_list(args):
    """list [--hub IP]"""
    hub_ip = args[0] if args else find_hub_ip()
    if not hub_ip:
        print("未发现Hub，请指定 IP: list <HubIP>")
        sys.exit(1)

    base_url = f"http://{hub_ip}:{HUB_PORT}"
    code, body = http_request("GET", f"{base_url}/api/mcp")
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


def cmd_remove(args):
    """remove <name> [--hub IP]"""
    if not args:
        print("用法: remove <name> [--hub IP]")
        sys.exit(1)
    name = args[0]
    hub_ip = args[1] if len(args) > 1 and not args[1].startswith("--") else None
    if not hub_ip:
        hub_ip = find_hub_ip()
        if not hub_ip:
            print("未发现Hub，请指定 IP: remove <name> <HubIP>")
            sys.exit(1)
    base_url = f"http://{hub_ip}:{HUB_PORT}"
    code, body = http_request("DELETE", f"{base_url}/api/mcp?name={name}")
    print(f"删除 {'成功' if code == 200 else '失败'} ({code}): {body}")


def cmd_health(args):
    """health [--hub IP]"""
    hub_ip = args[0] if args else find_hub_ip()
    if not hub_ip:
        print("未发现Hub，请指定 IP: health <HubIP>")
        sys.exit(1)
    base_url = f"http://{hub_ip}:{HUB_PORT}"
    code, body = http_request("GET", f"{base_url}/api/health")
    print(f"健康状态 ({code}): {body}")


def cmd_serve(args):
    """serve --name <name> [--port PORT] [--hub IP]"""
    name = "电脑"
    port = 3000
    hub_ip = None

    i = 0
    while i < len(args):
        if args[i] == "--name" and i + 1 < len(args):
            name = args[i + 1]; i += 2
        elif args[i] == "--port" and i + 1 < len(args):
            port = int(args[i + 1]); i += 2
        elif args[i] == "--hub" and i + 1 < len(args):
            hub_ip = args[i + 1]; i += 2
        else:
            i += 1

    serve_device(name, port, hub_ip)


def cmd_discover(args):
    """discover [timeout]"""
    timeout = int(args[0]) if args else 5
    hubs = discover_hub(timeout)
    if not hubs:
        print("未发现 MCP Hub")
    else:
        for h in hubs:
            print(f"  {h['ip']}:{h['port']}  ({h['name']})")


# ---------- 入口 ----------

USAGE = """\
MCP 设备模拟器 + Hub 测试客户端

无参数运行 = 默认启动模拟设备并注册到Hub (Ctrl+C 退出时自动取消注册)

命令:
  serve    启动模拟MCP设备并注册到Hub (默认行为)
           serve --name <name> [--port PORT] [--hub IP]

  register 注册设备到Hub (不启动服务)
           register <name> <endpoint> [--hub IP] [--tools t1 t2 ...] [--desc 描述]

  list     查询Hub已注册设备
  remove   删除设备: remove <name> [--hub IP]
  health   Hub健康检查
  discover mDNS发现Hub: discover [timeout]

示例测试流程:
  # 终端1: 直接运行(默认serve，自动发现Hub并注册，端口3000)
  python3 mcp_device_sim.py

  # 或指定名称/端口/Hub
  python3 mcp_device_sim.py serve --name my-pc --port 3000

  # 终端2: 确认注册成功
  python3 mcp_device_sim.py list

  # 对AI模块说话: "打开my-pc的qq" / "查询my-pc状态"
  # 观察终端1是否收到WT32转发的HTTP POST
"""


def main():
    # 无参数 = 默认 serve (启动模拟设备并注册)
    if len(sys.argv) < 2:
        cmd_serve([])
        return

    cmd = sys.argv[1]
    args = sys.argv[2:]

    if cmd == "serve":
        cmd_serve(args)
    elif cmd == "register":
        cmd_register(args)
    elif cmd == "list":
        cmd_list(args)
    elif cmd == "remove":
        cmd_remove(args)
    elif cmd == "health":
        cmd_health(args)
    elif cmd == "discover":
        cmd_discover(args)
    elif cmd in ("-h", "--help", "help"):
        print(USAGE)
        sys.exit(0)
    else:
        print(f"未知命令: {cmd}")
        print(USAGE)
        sys.exit(1)


if __name__ == "__main__":
    main()
