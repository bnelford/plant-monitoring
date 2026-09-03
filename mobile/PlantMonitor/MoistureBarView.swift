import SwiftUI

struct MoistureBarView: View {
    let moisture: Double?
    let threshold: Double?
    let greenLo: Double?
    let greenHi: Double?
    let targetTolerance: Double?
    let ledBandWidth: Double?

    private let barHeight: CGFloat = 10
    private let caretSize: CGFloat = 5

    private var tol: Double { targetTolerance ?? 10 }
    private var bw: Double { ledBandWidth ?? 20 }
    private var th: Double { threshold ?? 40 }
    private var gl: Double { greenLo ?? (th + tol) }
    private var gh: Double { greenHi ?? (th + bw + tol) }
    private var oh: Double { (greenHi ?? (th + bw + tol)) + tol }

    private var barMax: Double { max(100, oh + 10) }

    private func pct(_ v: Double) -> CGFloat {
        CGFloat(max(0, min(100, v / barMax * 100)))
    }

    private func caretX() -> CGFloat {
        guard let m = moisture else { return 50 }
        return pct(m)
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            GeometryReader { geo in
                let w = geo.size.width
                ZStack(alignment: .topLeading) {
                    // Bar — 5 segments
                    HStack(spacing: 0) {
                        Color.red
                            .frame(width: w * pct(th) / 100)
                        Color.yellow
                            .frame(width: w * (pct(gl) - pct(th)) / 100)
                        Color.green
                            .frame(width: w * (pct(gh) - pct(gl)) / 100)
                        Color.yellow
                            .frame(width: w * (pct(oh) - pct(gh)) / 100)
                        Color.red
                    }
                    .frame(height: barHeight)
                    .clipShape(RoundedRectangle(cornerRadius: 5))

                    // Caret — inverted triangle above bar
                    let cx = w * caretX() / 100
                    Path { p in
                        p.move(to: CGPoint(x: cx, y: 0))
                        p.addLine(to: CGPoint(x: cx - caretSize, y: -caretSize * 1.2))
                        p.addLine(to: CGPoint(x: cx + caretSize, y: -caretSize * 1.2))
                        p.closeSubpath()
                    }
                    .fill(Color.white)
                    .shadow(color: .black.opacity(0.4), radius: 1)
                }
            }
            .frame(height: barHeight + caretSize + 2)
            .clipped()

            // Labels at key boundaries
            HStack(spacing: 0) {
                Text("0").font(.system(size: 9)).foregroundStyle(.secondary)
                Spacer(minLength: 0)
                Text("\(Int(th))%").font(.system(size: 9)).foregroundStyle(.secondary)
                Spacer(minLength: 0)
                Text("\(Int(gl))%").font(.system(size: 9)).foregroundStyle(.secondary)
                Spacer(minLength: 0)
                Text("\(Int(gh))%").font(.system(size: 9)).foregroundStyle(.secondary)
                Spacer(minLength: 0)
                Text("\(Int(oh))%").font(.system(size: 9)).foregroundStyle(.secondary)
                Spacer(minLength: 0)
                Text("100").font(.system(size: 9)).foregroundStyle(.secondary)
            }
        }
    }
}
