package pl.zabawa.optitransit.repositories;

import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.stereotype.Repository;
import pl.zabawa.optitransit.models.entities.TripEntity;

@Repository
public interface TripRepository extends JpaRepository<TripEntity, String> {
}
