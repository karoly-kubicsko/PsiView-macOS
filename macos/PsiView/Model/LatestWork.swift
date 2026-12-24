//
//  LatestWork.swift
//  PsiView
//
//  Computations in the background of which only the latest counts: a new one stops the one before.
//

import Foundation

final class LatestWork {
    private var task: CoreTask?
    var isRunning: Bool { task != nil }
    /// How far a picture has got, from 0 to 1.
    var progress: Double { task?.progress ?? 0 }

    /// `body` runs in the background, `done` on the main actor unless the work was stopped in the meantime.
    func run<Value: Sendable>(_ body: @escaping @Sendable (CoreTask) throws -> Value, done: @escaping @MainActor (Result<Value, any Error>) -> Void) {
        task?.cancel()
        let mine = CoreTask()
        task = mine
        DispatchQueue.global(qos: .userInitiated).async {
            let result = Result { try body(mine) }
            Task { @MainActor in
                guard self.task === mine else { return }
                self.task = nil
                if case .failure(let error) = result, error is CancellationError { return }
                done(result)
            }
        }
    }

    func cancel() {
        task?.cancel()
        task = nil
    }
}
