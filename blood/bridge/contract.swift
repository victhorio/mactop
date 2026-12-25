import CMactop
import Foundation

private func check(_ condition: @autoclosure () -> Bool, _ message: String) {
  precondition(condition(), message)
}

@main
enum BridgeContract {
  static func main() throws {
    try checkCContract()

    let demo = try NativeSampler(demo: true)
    let initial = try next(demo)
    check(initial.reset && initial.sequence == 0 && initial.time == 0, "missing initial update")
    check(initial.snapshot.tiers.map { $0.cores.count } == [4, 6, 6], "incomplete demo tiers")
    check(initial.snapshot.processes.count == 20, "incomplete process list")
    try demo.setFrequency(.four)
    let nextDemo = try next(demo)
    check(
      !nextDemo.reset && nextDemo.time > 0 && nextDemo.sequence > 0, "rate change reset sampling")
    try demo.setFrequency(.fifth)
    let beforeClose = ContinuousClock.now
    demo.close()
    check(ContinuousClock.now - beforeClose < .seconds(2), "quit waited for slow cadence")
    check(initial.snapshot.processes.first?.name == "OrbStack", "Swift snapshot lost ownership")

    let child = Process()
    let input = Pipe()
    child.executableURL = URL(fileURLWithPath: "/bin/sh")
    child.arguments = ["-c", "read -r signal && exec /bin/cat"]
    child.standardInput = input
    child.standardOutput = FileHandle.nullDevice
    try child.run()
    defer {
      try? input.fileHandleForWriting.close()
      child.waitUntilExit()
    }

    let live = try NativeSampler()
    defer { live.close() }
    let firstLive = try next(live)
    let physical = firstLive.snapshot.memory.total
    check(physical == ProcessInfo.processInfo.physicalMemory, "live RAM did not reconcile")
    check(firstLive.snapshot.tiers.allSatisfy { !$0.cores.isEmpty }, "live cores missing")
    check(
      firstLive.snapshot.processes.contains { $0.pid == ProcessInfo.processInfo.processIdentifier },
      "live processes did not include this client")
    let pid = child.processIdentifier
    guard let beforeExec = firstLive.snapshot.processes.first(where: { $0.pid == pid }) else {
      throw CollectionError("Live snapshot missed the child process")
    }
    check(!beforeExec.name.isEmpty && beforeExec.name != "cat", "missing original process name")
    try input.fileHandleForWriting.write(contentsOf: Data("exec\n".utf8))
    try live.setFrequency(.four)
    let secondLive = try next(live)
    check(
      secondLive.time > firstLive.time && secondLive.sequence > firstLive.sequence,
      "live readings did not advance")
    let deadline = ContinuousClock.now + .seconds(4)
    var reading = secondLive
    while !reading.snapshot.processes.contains(where: { $0.pid == pid && $0.name == "cat" }) {
      check(.now < deadline, "exec did not refresh the process name")
      reading = try next(live)
    }
    live.close()
    check(
      firstLive.snapshot.processes.first(where: { $0.pid == pid })?.name == beforeExec.name,
      "new readings changed an older snapshot")
    print("Blood bridge: snapshots, cadence, exec name refresh, and joined shutdown passed")
  }

  private static func next(_ sampler: NativeSampler) throws -> MetricsUpdate {
    let deadline = ContinuousClock.now + .seconds(4)
    while ContinuousClock.now < deadline {
      if let reading = try sampler.poll() { return reading }
      Thread.sleep(forTimeInterval: 0.015)
    }
    throw CollectionError("Timed out waiting for a reading")
  }

  private static func checkCContract() throws {
    var error = [CChar](repeating: 1, count: 128)
    guard let handle = mactop_start(1, &error, error.count) else {
      throw CollectionError(
        String(decoding: error.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self))
    }
    check(error[0] == 0, "successful start did not clear error")
    defer { mactop_destroy(handle) }
    check(mactop_set_interval(handle, 123) == -1, "invalid interval accepted")
    check(!String(cString: mactop_last_error(handle)).isEmpty, "missing interval diagnostic")
    check(mactop_poll(handle, nil) == -1, "null output accepted")
    check(mactop_set_interval(handle, 250) == 0, "valid interval rejected")
    Thread.sleep(forTimeInterval: 1)

    let address = UInt(bitPattern: handle)
    let finished = DispatchSemaphore(value: 0)
    Thread {
      defer { finished.signal() }
      let handle = OpaquePointer(bitPattern: address)!
      var reading = MactopSnapshot()
      check(mactop_poll(handle, &reading) == 1, "missing retained initial update")
      check(reading.sequence == 0 && reading.reset != 0, "initial update overwritten")
      check(reading.tier_count == 3 && reading.process_count == 20, "incomplete borrowed arrays")
      let firstCore = reading.tiers![0].cores![0]
      check(firstCore.isFinite, "borrowed core data unreadable")
      check(mactop_set_interval(handle, 5000) == 0, "could not slow down the worker")
      check(reading.tiers![0].cores![0] == firstCore, "rate command invalidated borrowed data")
      check(
        mactop_poll(handle, &reading) == 1 && reading.sequence >= 2, "latest slot built a queue")
      // A reading already in progress when the rate changed can still arrive.
      for _ in 0..<2 {
        let sequence = reading.sequence
        let status = mactop_poll(handle, &reading)
        if status == 0 {
          check(reading.sequence == sequence, "empty poll changed the output")
          return
        }
        check(status == 1, "poll after rate change failed")
      }
      preconditionFailure("expected an empty latest slot")
    }.start()
    check(finished.wait(timeout: .now() + 5) == .success, "foreign caller thread did not return")
  }
}
