import AppKit
import Combine
import MetricsCore
import SwiftUI

@MainActor
final class StatusController {
  let items: [MetricStatusItem]

  init(store: MonitorStore) {
    items = MetricPanel.allCases.reversed().map { MetricStatusItem(panel: $0, store: store) }
  }

  func show(_ panel: MetricPanel) {
    for item in items where item.panel != panel { item.popover.performClose(nil) }
    items.first { $0.panel == panel }?.show()
  }
}

@MainActor
final class MetricStatusItem: NSObject, NSPopoverDelegate {
  let panel: MetricPanel
  let statusItem = NSStatusBar.system.statusItem(withLength: 30)
  let popover = NSPopover()
  private let store: MonitorStore
  private let badge: MetricBadgeView
  private var observation: AnyCancellable?
  private var outsideClickMonitor: AnyCancellable?
  private struct StatusReading: Equatable {
    let percentage: Int?
    let stale: Bool
  }

  init(panel: MetricPanel, store: MonitorStore) {
    self.panel = panel
    self.store = store
    badge = MetricBadgeView(label: panel.menuLabel)
    super.init()
    statusItem.autosaveName = "mactop.\(panel.rawValue)"
    if let button = statusItem.button {
      button.target = self
      button.action = #selector(clicked)
      button.sendAction(on: [.leftMouseUp, .rightMouseUp])
      button.setAccessibilityHelp("Click for details. Right-click for update frequency or quit.")
      badge.frame = button.bounds
      badge.autoresizingMask = [.width, .height]
      button.addSubview(badge)
    }
    popover.behavior = .transient
    popover.delegate = self
    popover.animates = !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion
    popover.contentViewController = PanelViewController(store: store, panel: panel)
    observation = store.$state.map { state in
      let value = state.reading.map {
        panel == .cpu ? $0.snapshot.cpuPercent : $0.snapshot.memory.pressurePercent
      }
      return StatusReading(percentage: value.map { Int($0.rounded()) }, stale: state.isStale)
    }
    .removeDuplicates()
    .sink { [weak self] reading in self?.update(reading) }
  }

  @objc private func clicked() {
    if NSApp.currentEvent?.type == .rightMouseUp {
      openMenu()
    } else if popover.isShown {
      popover.performClose(nil)
    } else {
      show()
    }
  }

  func show() {
    guard let button = statusItem.button else { return }
    NSApp.activate()
    popover.show(relativeTo: button.bounds, of: button, preferredEdge: .minY)
    popover.contentViewController?.view.window?.makeKey()
  }

  func popoverWillShow(_ notification: Notification) {
    let monitor = NSEvent.addGlobalMonitorForEvents(
      matching: [.leftMouseDown, .rightMouseDown, .otherMouseDown]
    ) { [weak self] _ in
      guard let self else { return }
      // macOS can report a status-item click globally before forwarding it to
      // the button. Leave that click to the button's normal toggle/menu action.
      if let button = self.statusItem.button, let window = button.window,
        window.convertToScreen(button.convert(button.bounds, to: nil)).contains(
          NSEvent.mouseLocation)
      {
        return
      }
      self.popover.performClose(nil)
    }
    if let monitor {
      outsideClickMonitor = AnyCancellable { NSEvent.removeMonitor(monitor) }
    }
  }

  func popoverWillClose(_ notification: Notification) {
    outsideClickMonitor = nil
  }

  private func openMenu() {
    popover.performClose(nil)
    makeMenu().popUp(positioning: nil, at: NSEvent.mouseLocation, in: nil)
  }

  func makeMenu() -> NSMenu {
    let menu = NSMenu()
    let title = NSMenuItem(
      title: store.isDemo ? "mactop · Sample data" : "mactop", action: nil, keyEquivalent: "")
    title.isEnabled = false
    menu.addItem(title)
    menu.addItem(.separator())
    menu.addItem(.sectionHeader(title: "Update frequency"))
    for frequency in UpdateFrequency.allCases {
      let option = NSMenuItem(
        title: frequency.label, action: #selector(selectFrequency(_:)), keyEquivalent: "")
      option.target = self
      option.tag = Int(frequency.rawValue)
      option.state = frequency == store.frequency ? .on : .off
      menu.addItem(option)
    }
    menu.addItem(.separator())
    menu.addItem(
      NSMenuItem(
        title: "Quit mactop", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q"))
    return menu
  }

  @objc private func selectFrequency(_ item: NSMenuItem) {
    guard let frequency = UpdateFrequency(rawValue: UInt32(item.tag)) else { return }
    store.setFrequency(frequency)
  }

  private func update(_ reading: StatusReading) {
    badge.update(percentage: reading.percentage, stale: reading.stale)
    let metric = panel == .cpu ? "CPU active" : "Memory pressure"
    let mode = store.isDemo ? "mactop · Sample data" : "mactop"
    let suffix = reading.stale && reading.percentage != nil ? " (last reading)" : ""
    let description =
      "\(mode) · \(metric): \(reading.percentage.map { "\($0)%" } ?? "unavailable")\(suffix)"
    statusItem.button?.toolTip = description
    statusItem.button?.setAccessibilityLabel(description)
  }
}

@MainActor
private final class MetricBadgeView: NSView {
  private let label: String
  private var percentage: Int?
  private var stale = false

  init(label: String) {
    self.label = label
    super.init(frame: .zero)
  }

  required init?(coder: NSCoder) { nil }

  override func hitTest(_ point: NSPoint) -> NSView? { nil }

  override func viewDidChangeEffectiveAppearance() {
    super.viewDidChangeEffectiveAppearance()
    needsDisplay = true
  }

  func update(percentage: Int?, stale: Bool) {
    self.percentage = percentage
    self.stale = stale
    needsDisplay = true
  }

  override func draw(_ dirtyRect: NSRect) {
    let center = NSPoint(x: bounds.midX, y: bounds.midY)
    let opacity: CGFloat = stale ? 0.45 : 1
    drawArc(
      center: center, fraction: 1, color: NSColor.labelColor.withAlphaComponent(0.19 * opacity))
    if let percentage, percentage > 0 {
      drawArc(
        center: center, fraction: CGFloat(min(percentage, 100)) / 100,
        color: NSColor.systemBlue.withAlphaComponent(opacity))
    }
    let numberFont: NSFont =
      percentage == 100
      ? .systemFont(ofSize: 10, weight: .semibold, width: .condensed)
      : .monospacedDigitSystemFont(ofSize: 11, weight: .semibold)
    drawText(
      percentage.map { String($0) } ?? "—",
      centeredAt: NSPoint(x: center.x, y: center.y + 1),
      font: numberFont,
      color: NSColor.labelColor.withAlphaComponent(opacity))
    drawText(
      label, centeredAt: NSPoint(x: center.x, y: center.y - 7),
      font: .systemFont(ofSize: 7, weight: .semibold),
      color: NSColor.labelColor.withAlphaComponent(0.75 * opacity))
  }

  private func drawArc(center: NSPoint, fraction: CGFloat, color: NSColor) {
    let arc = NSBezierPath()
    arc.appendArc(
      withCenter: center, radius: 10, startAngle: 200, endAngle: 200 - 220 * fraction,
      clockwise: true)
    arc.lineWidth = 1.75
    arc.lineCapStyle = .round
    color.setStroke()
    arc.stroke()
  }

  private func drawText(_ text: String, centeredAt center: NSPoint, font: NSFont, color: NSColor) {
    let text = NSAttributedString(string: text, attributes: [.font: font, .foregroundColor: color])
    let size = text.size()
    text.draw(at: NSPoint(x: center.x - size.width / 2, y: center.y - size.height / 2))
  }
}

@MainActor
final class PanelViewController: NSViewController {
  private let panel: MetricPanelView

  init(store: MonitorStore, panel: MetricPanel) {
    self.panel = MetricPanelView(store: store, panel: panel)
    super.init(nibName: nil, bundle: nil)
  }

  required init?(coder: NSCoder) { nil }

  override func loadView() {
    let hosting = NSHostingView(rootView: panel)
    hosting.translatesAutoresizingMaskIntoConstraints = false
    let container = NSView()
    container.addSubview(hosting)
    NSLayoutConstraint.activate([
      hosting.leadingAnchor.constraint(equalTo: container.leadingAnchor),
      hosting.trailingAnchor.constraint(equalTo: container.trailingAnchor),
      hosting.topAnchor.constraint(equalTo: container.topAnchor),
      hosting.bottomAnchor.constraint(equalTo: container.bottomAnchor),
    ])
    view = container
    preferredContentSize = container.fittingSize
  }

  override func viewDidLayout() {
    super.viewDidLayout()
    let size = view.fittingSize
    if preferredContentSize != size { preferredContentSize = size }
  }
}
