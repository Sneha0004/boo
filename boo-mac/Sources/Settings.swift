import ServiceManagement
import SwiftUI

/// Names of the saved settings. UserDefaults is the single source of truth: the menu and
/// the window both write to it, and the app applies whatever changed.
enum Setting {
    static let scale = "scale", follows = "follows", wanders = "wanders"
    static let sleepAfter = "sleepAfterMinutes"      // 0 = never
    static let nap = "napMinutes"                    // naps last between this and twice this; 0 = until woken
    static let seeThrough = "sleepSeeThrough"        // 0...0.8
    static let sideArea = "sideArea"                 // share of the screen width, each side
    static let weight = "weight"                     // 1 = as light as it first was
    static let hidesInFullScreen = "hidesInFullScreen"
    static let cobwebs = "cobwebs", nudges = "nudges"

    static let defaults: [String: Any] = [
        scale: 3, follows: false, wanders: true, sideArea: 0.15, weight: 1.25, hidesInFullScreen: true,
        sleepAfter: 5, nap: 5, seeThrough: 0.3, cobwebs: true, nudges: true,
    ]
}

struct SettingsView: View {
    @AppStorage(Setting.scale) private var scale = 3
    @AppStorage(Setting.follows) private var follows = false
    @AppStorage(Setting.wanders) private var wanders = true
    @AppStorage(Setting.sideArea) private var sideArea = 0.15
    @AppStorage(Setting.weight) private var weight = 1.25
    @AppStorage(Setting.hidesInFullScreen) private var hidesInFullScreen = true
    @AppStorage(Setting.sleepAfter) private var sleepAfter = 5
    @AppStorage(Setting.nap) private var nap = 5
    @AppStorage(Setting.seeThrough) private var seeThrough = 0.3
    @AppStorage(Setting.cobwebs) private var cobwebs = true
    @AppStorage(Setting.nudges) private var nudges = true

    @State private var opensAtLogin = SMAppService.mainApp.status == .enabled
    @State private var loginProblem: String?
    @State private var canSeeInside = Surroundings.canSeeInsideWindows

    var body: some View {
        Form {
            Section("Boo") {
                Picker("Size", selection: $scale) {
                    Text("Small").tag(2)
                    Text("Medium").tag(3)
                    Text("Large").tag(4)
                }
                .pickerStyle(.segmented)
                LabeledContent("Weight") {
                    HStack {
                        Slider(value: $weight, in: 0.5...3) { EmptyView() } minimumValueLabel: { Text("Light") } maximumValueLabel: { Text("Heavy") }
                        Text(weight, format: .percent.precision(.fractionLength(0)))
                            .monospacedDigit().frame(width: 40, alignment: .trailing)
                    }
                }
                Toggle("Hide in full screen", isOn: $hidesInFullScreen)
                Toggle("Open at login", isOn: Binding(get: { opensAtLogin }, set: setOpensAtLogin))
                if let loginProblem { Text(loginProblem).font(.caption).foregroundStyle(.red) }
            }
            Section {
                Toggle("Follow my cursor", isOn: $follows)
                Toggle("Wander around", isOn: $wanders).disabled(follows)
                LabeledContent("Area on each side") {
                    HStack {
                        Slider(value: $sideArea, in: 0.05...0.5)
                        Text(sideArea, format: .percent.precision(.fractionLength(0)))
                            .monospacedDigit().frame(width: 40, alignment: .trailing)
                    }
                }
                .disabled(follows || !wanders)
            } header: {
                Text("Moving around")
            } footer: {
                Text("Boo mostly keeps to this much of the screen on the left and right. Drag it anywhere else and it stays around there.")
                    .font(.caption).foregroundStyle(.secondary)
            }
            Section("When ignored") {
                Picker("Fall asleep after", selection: $sleepAfter) {
                    ForEach([1, 5, 10, 15, 30], id: \.self) { Text($0 == 1 ? "1 minute" : "\($0) minutes").tag($0) }
                    Text("Never").tag(0)
                }
                Group {
                    Picker("Wake up after", selection: $nap) {
                        ForEach([2, 5, 10, 20], id: \.self) { Text("\($0)–\($0 * 2) minutes").tag($0) }
                        Text("Only when I wake it").tag(0)
                    }
                    LabeledContent("See-through while asleep") {
                        HStack {
                            Slider(value: $seeThrough, in: 0...0.8)
                            Text(seeThrough, format: .percent.precision(.fractionLength(0)))
                                .monospacedDigit().frame(width: 40, alignment: .trailing)
                        }
                    }
                    Toggle("Gather cobwebs", isOn: $cobwebs)
                }
                .disabled(sleepAfter == 0)
            }
            Section {
                Toggle("Nudge something after waking up", isOn: $nudges)
                LabeledContent("Buttons and text") {
                    if canSeeInside {
                        Text("Allowed")
                    } else {
                        Button("Allow…") { Surroundings.askToSeeInsideWindows() }
                    }
                }
            } header: {
                Text("Nudging")
            } footer: {
                Text("Without access, Boo nudges windows and the edge of the screen. It sees where buttons and text are, not what they say.")
                    .font(.caption).foregroundStyle(.secondary)
            }
        }
        .formStyle(.grouped)
        .frame(width: 420)
        .fixedSize(horizontal: false, vertical: true)
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
            canSeeInside = Surroundings.canSeeInsideWindows
            opensAtLogin = SMAppService.mainApp.status == .enabled
        }
    }

    private func setOpensAtLogin(_ on: Bool) {
        do {
            if on { try SMAppService.mainApp.register() } else { try SMAppService.mainApp.unregister() }
            loginProblem = nil
        } catch {
            loginProblem = error.localizedDescription
        }
        opensAtLogin = SMAppService.mainApp.status == .enabled
    }
}
