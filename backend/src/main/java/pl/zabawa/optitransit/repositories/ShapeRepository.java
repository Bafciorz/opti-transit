package pl.zabawa.optitransit.repositories;

import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.stereotype.Repository;
import pl.zabawa.optitransit.models.entities.ShapePointEntity;
import pl.zabawa.optitransit.models.entities.ShapePointId;

import java.util.List;

@Repository
public interface ShapeRepository extends JpaRepository<ShapePointEntity, ShapePointId> {

    List<ShapePointEntity> findByIdShapeIdOrderByIdSequenceAsc(String shapeId);
}
